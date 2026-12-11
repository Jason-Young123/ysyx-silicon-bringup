#!/usr/bin/env python3
"""Original HFP-LINK host-side writer. Python 3, Linux/WSL2, no dependencies."""
import argparse
import ctypes as C
import fcntl
import hashlib
import os
from pathlib import Path
import stat
import struct
import sys
import time

SECTOR = 512
BLOCKS = 7
CHUNK = SECTOR * BLOCKS
FIRST_LBA = 292
DISK_BYTES = 16 * 1024 * 1024
MAX_IMAGE = 8 * 1024 * 1024
SG_IO = 0x2285
TO_DEV, FROM_DEV = -2, -3
TIMEOUT_MS = 30000
SYS = Path("/sys/class/block")

class SG(C.Structure):
    _fields_ = [
        ("interface_id", C.c_int), ("dxfer_direction", C.c_int),
        ("cmd_len", C.c_ubyte), ("mx_sb_len", C.c_ubyte),
        ("iovec_count", C.c_ushort), ("dxfer_len", C.c_uint),
        ("dxferp", C.c_void_p), ("cmdp", C.c_void_p), ("sbp", C.c_void_p),
        ("timeout", C.c_uint), ("flags", C.c_uint), ("pack_id", C.c_int),
        ("usr_ptr", C.c_void_p), ("status", C.c_ubyte),
        ("masked_status", C.c_ubyte), ("msg_status", C.c_ubyte),
        ("sb_len_wr", C.c_ubyte), ("host_status", C.c_ushort),
        ("driver_status", C.c_ushort), ("resid", C.c_int),
        ("duration", C.c_uint), ("info", C.c_uint),
    ]

def read(p):
    return p.read_text().strip()

def require(ok, message):
    if not ok:
        raise RuntimeError(message)

def identify(p):
    if (p / "partition").exists():
        return None
    for u in p.resolve().parents:
        if (u / "idVendor").exists() and (u / "idProduct").exists():
            if (read(u / "idVendor"), read(u / "idProduct")) != ("1a86", "5722"):
                return None
            if not (u / "serial").exists() or read(u / "serial") != "2023-2-24":
                return None
            if read(p / "device/vendor") != "YSYX-HFP" or read(p / "device/model") != "FLASH-PROGRAMMER":
                return None
            if read(p / "device/rev") != "1.00" or int(read(p / "size")) * 512 != DISK_BYTES:
                return None
            if int(read(p / "queue/logical_block_size")) != SECTOR:
                return None
            return str(u), read(u / "busnum"), read(u / "devnum")
    return None

def candidates():
    out = []
    for p in SYS.iterdir():
        try:
            ident = identify(p)
            if ident:
                out.append((p, ident))
        except (OSError, ValueError):
            continue
    return out

def check_idle(p):
    require(not any((p / "holders").iterdir()), "Device has block holders")
    children = [q for q in SYS.iterdir() if (q / "partition").exists() and q.resolve().parent == p.resolve()]
    require(not children, "Unexpected partition(s); original HFP-LINK should be a whole-disk FAT volume")
    dev = read(p / "dev")
    for line in Path("/proc/self/mountinfo").read_text().splitlines():
        require(line.split()[2] != dev, "Device is mounted; unmount it, then power-cycle")
    vals = list(map(int, read(p / "stat").split()))
    require(len(vals) >= 11 and vals[4:8] == [0, 0, 0, 0] and vals[8] == 0,
            "Block writes or active I/O detected; power-cycle and reattach without mounting")
    require(read(p / "ro") == "0", "Device is read-only")

def sg(fd, cdb, direction, payload):
    cmd = (C.c_ubyte * len(cdb)).from_buffer_copy(cdb)
    buf = C.create_string_buffer(payload) if isinstance(payload, bytes) else C.create_string_buffer(payload)
    length = len(payload) if isinstance(payload, bytes) else payload
    sense = (C.c_ubyte * 64)()
    h = SG()
    h.interface_id = ord("S")
    h.dxfer_direction = direction
    h.cmd_len, h.mx_sb_len, h.dxfer_len = len(cdb), len(sense), length
    h.dxferp, h.cmdp, h.sbp = C.addressof(buf), C.addressof(cmd), C.addressof(sense)
    h.timeout = TIMEOUT_MS
    libc = C.CDLL(None, use_errno=True)
    libc.ioctl.argtypes = [C.c_int, C.c_ulong, C.c_void_p]
    libc.ioctl.restype = C.c_int
    if libc.ioctl(fd, SG_IO, C.byref(h)) < 0:
        err = C.get_errno()
        raise OSError(err, os.strerror(err))
    require(not (h.status or h.masked_status or h.msg_status or h.host_status or h.driver_status or h.resid or (h.info & 1)),
            f"SCSI error CDB={cdb.hex()} status={h.status:#x} host={h.host_status:#x} driver={h.driver_status:#x} resid={h.resid} sense={bytes(sense[:h.sb_len_wr]).hex()}")
    return buf.raw[:length]

def probe(fd):
    data = sg(fd, bytes.fromhex("12 00 00 00 24 00"), FROM_DEV, 36)
    require(data[0] == 0 and data[8:16] == b"YSYX-HFP" and data[16:32] == b"FLASH-PROGRAMMER" and data[32:36] == b"1.00", "INQUIRY mismatch")
    last, size = struct.unpack(">II", sg(fd, bytes.fromhex("25 00 00 00 00 00 00 00 00 00"), FROM_DEV, 8))
    require((last, size) == (32767, SECTOR), "READ CAPACITY mismatch")

def write_cdb(lba):
    require(FIRST_LBA <= lba and lba + BLOCKS <= DISK_BYTES // SECTOR, "LBA out of bounds")
    return struct.pack(">BBIBHB", 0x2A, 0, lba, 0, BLOCKS, 0)

def plan(image):
    require(0 < len(image) <= MAX_IMAGE, "Image must be 1 byte to 8 MiB")
    padded = image + b"\xff" * (-len(image) % CHUNK)
    end_lba = FIRST_LBA + len(padded) // SECTOR - 1
    erase_end = ((len(padded) - 1) // 4032 + 1) * 4096
    require(end_lba < DISK_BYTES // SECTOR and erase_end <= DISK_BYTES, "Image exceeds safe range")
    return padded, end_lba, erase_end

def self_test():
    for n in (1, 448, 3584, 3585, 7528, 51904, MAX_IMAGE):
        payload, last, erase_end = plan(b"\x5a" * n)
        addr = total = count = 0
        for off in range(0, len(payload), CHUNK):
            cdb = write_cdb(FIRST_LBA + off // SECTOR)
            assert len(cdb) == 10 and cdb[0] == 0x2a and cdb[7:9] == b"\x00\x07"
            total += CHUNK
            for _ in range(CHUNK // 64):
                count += 1
                if count == 7:
                    count = 0
                    addr += 448
                assert not (total - addr < 448 and count)
            assert addr == total and count == 0
        assert addr == len(payload) and last < 32768 and erase_end <= DISK_BYTES
    print("PASS: command encoding, padding, original firmware tail-branch invariant (7 sizes)")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", nargs="?", type=Path)
    ap.add_argument("--write", action="store_true", help="actually program application SPI Flash")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        require(not args.write and args.image is None, "--self-test must be used alone")
        self_test()
        return
    require(args.image is not None and args.image.is_file(), "Provide a regular .bin image")
    require(0 < args.image.stat().st_size <= MAX_IMAGE, "Image size outside 1 byte to 8 MiB")
    image = args.image.read_bytes()
    padded, end_lba, erase_end = plan(image)
    print(f"Image: {args.image} ({len(image)} bytes)")
    print(f"SHA256: {hashlib.sha256(image).hexdigest()}")
    print(f"Transfer: {len(padded)} bytes / {len(padded)//CHUNK} commands / LBA {FIRST_LBA}..{end_lba}")
    print(f"Flash program: [0, 0x{len(padded):x}); erase: [0, 0x{erase_end:x})")
    print("Existing application/data in the erase range WILL be lost if --write is used.")
    if not args.write:
        print("DRY RUN: no device opened, no writes performed.")
        return
    require(os.geteuid() == 0, "Run --write with sudo")
    require("microsoft" in os.uname().release.lower(), "This writer is restricted to WSL")
    lock = os.open("/run/lock/hfplink-wsl.lock", os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        found = candidates()
        require(len(found) == 1, f"Expected exactly one matching original HFP-LINK, found {len(found)}")
        p, ident = found[0]
        check_idle(p)
        dev = "/dev/" + p.name
        fd = os.open(dev, os.O_RDWR | os.O_EXCL | os.O_CLOEXEC | os.O_NOFOLLOW)
        try:
            st = os.fstat(fd)
            require(stat.S_ISBLK(st.st_mode) and f"{os.major(st.st_rdev)}:{os.minor(st.st_rdev)}" == read(p / "dev"), "Device identity changed")
            require(identify(p) == ident, "USB identity changed")
            check_idle(p)
            probe(fd)
            token = hashlib.sha256("|".join(ident).encode()).hexdigest()
            marker = Path("/run/lock") / ("hfplink-used-" + token)
            require(not marker.exists(), "This USB enumeration was already used; power-cycle and reattach")
            print(f"Target: {dev}, USB bus={ident[1]} device={ident[2]}")
            require(input("Fresh power-on, never mounted, ready to overwrite application? Type FLASH: ") == "FLASH", "Cancelled")
            require(identify(p) == ident, "USB identity changed")
            check_idle(p)
            m = os.open(marker, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
            os.close(m)
            start = time.monotonic()
            for off in range(0, len(padded), CHUNK):
                require(identify(p) == ident, "USB identity changed during transfer")
                lba = FIRST_LBA + off // SECTOR
                sg(fd, write_cdb(lba), TO_DEV, padded[off:off + CHUNK])
                done = off + CHUNK
                print(f"\r{done:9d}/{len(padded)} bytes  {done/len(padded):6.1%}  {done/max(time.monotonic()-start, 0.001):.0f} B/s", end="", flush=True)
            print("\nTRANSPORT COMPLETE (not a physical Flash read-back verification).")
            print("Close the connection, return LINK to RUN, reboot and verify the application.")
        finally:
            os.close(fd)
    finally:
        os.close(lock)

if __name__ == "__main__":
    try:
        main()
    except (Exception, KeyboardInterrupt) as exc:
        print(f"\nABORT: {exc or 'interrupted'}", file=sys.stderr)
        print("Do not retry in the same power session. Power-cycle HFP-LINK and reattach before any new attempt.", file=sys.stderr)
        sys.exit(1)
