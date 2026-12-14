# Functional RV32E model for the linked wifi_rx_burst; optional 4x8-byte direct-mapped cache.
import re
import sys
from pathlib import Path
s=Path(sys.argv[1] if len(sys.argv)>1 else 'build/retrosoc_fw.txt').read_text()
s=s.split('<wifi_rx_burst>:',1)[1].split('\n\n',1)[0]
code={int(a,16):int(w,16) for a,w in re.findall(r'^([0-9a-f]+):\s+([0-9a-f]{8})\s',s,re.M)}
def sx(v,n): return (v^(1<<(n-1)))-(1<<(n-1))
def run(data, cap=16384, timeout=None, miss_ticks=0, start=5000):
    T=2604; end=start+len(data)*10*T
    deadline=timeout or end+2000000
    regs=[0]*16; buf=0x10000; sp=0x20000; sentinel=0x1234
    regs[1]=sentinel;regs[2]=sp;regs[10:14]=[buf,cap,T,deadline]
    mem={};pc=min(code);now=0;cache=[-1]*4
    def read(a,n):
        if a==0x02000000: return now
        if a==0x10100004:
            t=(now-start)//T
            if t<0 or t>=len(data)*10: return 1<<26
            q,i=divmod(t,10)
            return ((0 if i==0 else 1 if i==9 else (data[q]>>(i-1))&1)<<26)
        return sum(mem.get(a+i,0)<<(i*8) for i in range(n))
    def write(a,v,n):
        for i in range(n):mem[a+i]=(v>>(8*i))&255
    while pc!=sentinel:
        line=pc>>3; idx=line&3
        if cache[idx]!=line: now+=miss_ticks; cache[idx]=line
        w=code[pc]; op=w&127; rd=(w>>7)&31; f=(w>>12)&7; r1=(w>>15)&31;r2=(w>>20)&31
        nxt=pc+4; val=None; now+=2
        if op==0x37:val=w&0xfffff000
        elif op==0x13:
            a=regs[r1]; im=sx(w>>20,12)
            if f==0:val=a+im
            elif f==1:val=a<<(im&31)
            elif f==5:val=a>>(im&31)
            elif f==7:val=a&im
            else:raise ValueError(hex(w))
        elif op==0x33:
            a,b=regs[r1],regs[r2]
            if f==0:val=a-b if w>>30&1 else a+b
            elif f==6:val=a|b
            else:raise ValueError(hex(w))
        elif op==3:
            now+=73;val=read((regs[r1]+sx(w>>20,12))&0xffffffff,4 if f==2 else 1)
        elif op==0x23:
            now+=73;write((regs[r1]+sx(((w>>25)<<5)|rd,12))&0xffffffff,regs[r2],4 if f==2 else 1)
        elif op==0x63:
            a,b=regs[r1],regs[r2]
            cond={0:a==b,1:a!=b,4:sx(a,32)<sx(b,32),5:sx(a,32)>=sx(b,32),6:a<b,7:a>=b}[f]
            if cond:nxt=pc+sx(((w>>31)<<12)|(((w>>7)&1)<<11)|(((w>>25)&63)<<5)|(((w>>8)&15)<<1),13)
        elif op==0x6f:
            val=pc+4;nxt=pc+sx(((w>>31)<<20)|(((w>>12)&255)<<12)|(((w>>20)&1)<<11)|(((w>>21)&1023)<<1),21)
        elif op==0x67:
            val=pc+4;nxt=(regs[r1]+sx(w>>20,12))&~1
        else:raise ValueError(hex(w))
        if val is not None and rd:regs[rd]=val&0xffffffff
        pc=nxt
        assert now<deadline+1000000
    n=cap-(regs[10]&65535); st=regs[10]>>16
    assert regs[1]==sentinel and regs[2]==sp
    return st,bytes(mem.get(buf+i,0) for i in range(n)),now
for data in [b"\r\nOK\r\n", b"ERROR\r\n", b"NOK\r\nXFAIL\r\nXERROR\r\nOK\r\n", b"+CWLAP:(3,\"foo\",-56,\"00:11:22:33:44:55\",1,0,0)\r\n"*15+b"\r\nOK\r\n", bytes(range(256))]:
    st,received,t=run(data)
    assert st==1 and received==data,(st,received[:100],len(received))
    assert t < 5000+len(data)*10*2604+1000000
    print("PASS quiet window",len(received),"ticks",t)
st,b,t=run(b"abcde",cap=3);assert (st,b)==(0,b"abc")
print("PASS buffer full")
st,b,t=run(b"",timeout=100000);assert (st,b)==(1,b"")
print("PASS first-byte timeout")

# Synthetic cache miss penalty, not a calibrated board timing model.
for offset in (5000, 5040, 5100, 5200):
    sample = bytes(range(256))
    st,b,t = run(sample, miss_ticks=150, start=offset)
    assert st==1 and b==sample,(st,len(b),offset)
print("PASS 256-byte burst, modeled 4x8-byte cache, 150-tick line-miss penalty")
