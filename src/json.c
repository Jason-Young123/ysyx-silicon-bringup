#include "json.h"
#include <string.h>
#pragma GCC optimize ("Os")
static const char *ws(const char *p,const char *e) { while(p<e && (*p==' '||*p=='\r'||*p=='\n'||*p=='\t')) ++p; return p; }
static const char *quoted(const char *p,const char *e) {
    if(p==e||*p++!='"') return 0;
    while(p<e) { char c=*p++; if(c=='"') return p; if((unsigned char)c<32u) return 0; if(c=='\\') {if(p==e) return 0; ++p;} }
    return 0;
}
static const char *value(const char *p,const char *e,unsigned depth) {
    p=ws(p,e); if(p==e||depth>12) return 0;
    if(*p=='"') return quoted(p,e);
    if(*p=='{'||*p=='[') {
        bool obj=*p=='{'; char end=obj?'}':']'; p=ws(p+1,e);
        if(p<e&&*p==end) return p+1;
        while(p<e) {
            if(obj) {p=quoted(p,e); if(!p) return 0; p=ws(p,e); if(p==e||*p++!=':') return 0;}
            p=value(p,e,depth+1); if(!p) return 0; p=ws(p,e);
            if(p==e) return 0;
            if(*p==end) return p+1;
            if(*p++!=',') return 0;
            p=ws(p,e);
        }
        return 0;
    }
    const char *q=p;
    while(p<e && *p!=','&&*p!=']'&&*p!='}'&&ws(p,e)==p) ++p;
    return p==q?0:p;
}
bool json_root(const char *p,uint32_t n,json_t *out) {
    if(!p||!out) return false;
    const char *e=p+n; p=ws(p,e); const char *q=value(p,e,0);
    if(!q||ws(q,e)!=e) return false;
    *out=(json_t){p,(uint32_t)(q-p)}; return true;
}
bool json_eq(json_t v,const char *s) {uint32_t n=(uint32_t)strlen(s); return v.n==n+2u&&v.p[0]=='"'&&v.p[v.n-1]=='"'&&!memcmp(v.p+1,s,n);}
static bool find(json_t v,const char *key,uint32_t index,json_t *out) {
    if(!out||v.n<2||v.p[0]!=(key?'{':'[')) return false;
    const char *e=v.p+v.n-1,*p=ws(v.p+1,e);
    while(p<e) {
        bool hit=false;
        if(key) {const char *q=quoted(p,e); if(!q) return false; hit=json_eq((json_t){p,(uint32_t)(q-p)},key); p=ws(q,e); if(p==e||*p++!=':') return false;}
        else hit=index--==0u;
        p=ws(p,e); const char *q=value(p,e,0); if(!q) return false;
        if(hit) {*out=(json_t){p,(uint32_t)(q-p)}; return true;}
        p=ws(q,e); if(p==e||*p++!=',') break; p=ws(p,e);
    }
    return false;
}
bool json_get(json_t v,const char *key,json_t *out) {return key&&find(v,key,0,out);}
bool json_index(json_t v,uint32_t i,json_t *out) {return find(v,0,i,out);}
bool json_fixed(json_t v,uint32_t decimals,int32_t *out) {
    if(!out||!v.n||decimals>6) return false;
    const char *p=v.p,*e=p+v.n; bool neg=*p=='-'; if(neg) ++p;
    if(p==e||*p<'0'||*p>'9') return false;
    uint32_t n=0,k=0,round=0;
    while(p<e&&*p>='0'&&*p<='9') {if(n>214748364u) return false; n=n*10u+(uint32_t)(*p++-'0'); if(n>2147483647u) return false;}
    if(p<e&&*p=='.') {
        ++p; if(p==e||*p<'0'||*p>'9') return false;
        while(p<e&&*p>='0'&&*p<='9') {uint32_t d=(uint32_t)(*p++-'0'); if(k<decimals) {if(n>214748364u) return false; n=n*10u+d; if(n>2147483647u) return false;} else if(k==decimals) round=d>=5; ++k;}
    }
    if(p!=e) return false;
    while(k<decimals) {if(n>214748364u) return false; n*=10u; ++k;}
    if(n>2147483647u-round) return false;
    *out=neg?-(int32_t)(n+round):(int32_t)(n+round); return true;
}
bool json_ascii(json_t v,char *out,uint32_t cap) {
    if(!out||!cap||v.n<2||v.p[0]!='"'||v.p[v.n-1]!='"') return false;
    uint32_t i=1,j=0;
    while(i<v.n-1&&j+1<cap) {
        unsigned char c=(unsigned char)v.p[i++];
        if(c=='\\') {if(i>=v.n-1) return false; c=(unsigned char)v.p[i++]; if(c=='u') {if(i+4>v.n-1) return false; i+=4;c='?';} else if(c!='"'&&c!='\\'&&c!='/') c=' ';}
        else if(c>=128) {while(i<v.n-1&&((unsigned char)v.p[i]&0xc0u)==0x80u) ++i; c='?';}
        out[j++]=(char)(c>=32&&c<127?c:'?');
    }
    out[j]=0; return true;
}
