#!/usr/bin/env python3
"""blackOS build driver.

Intermediates -> build/     Final VMware deliverables -> dist/
The guest boots from a plain hard-disk VMDK (no floppy image of any kind).
"""
import math
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "build"
DIST = ROOT / "dist"
SRC = ROOT / "kernel"
BOOT = ROOT / "boot"

DISK_SECTORS = 131072          # 64 MiB hard disk (VMDK extent)
STAGE2_SECTORS = 16
KERNEL_LBA = 64
FS_LBA = 2048


def run(cmd, **kw):
    printable = " ".join(str(c) for c in cmd)
    print("  $ " + printable, flush=True)
    r = subprocess.run([str(c) for c in cmd], cwd=ROOT,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, **kw)
    if r.returncode != 0:
        print(r.stdout)
        raise SystemExit("BUILD FAILED (exit %d): %s" % (r.returncode, printable))
    return r.stdout


def find_tool(name):
    p = shutil.which(name)
    if p:
        return p
    for base in (Path(r"C:\Program Files\llvm-mingw-20251216-ucrt-x86_64\bin"),):
        for ext in (".exe", ""):
            q = base / (name + ext)
            if q.exists():
                return str(q)
    raise SystemExit("Required tool not found: " + name)


def clean():
    for d in (BUILD, DIST):
        if d.exists():
            shutil.rmtree(d)
    BUILD.mkdir(parents=True)
    DIST.mkdir(parents=True)


def compile_kernel(clang, objs):
    cflags = [
        "-target", "i686-unknown-none", "-m32", "-std=c11",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-pic", "-fno-asynchronous-unwind-tables",
        "-fno-exceptions", "-mno-sse", "-mno-mmx",
        "-Wall", "-Wextra",
        "-Wno-unused-parameter", "-Wno-unused-but-set-variable",
        "-Wno-sign-compare", "-O2", "-g",
        "-I" + str(SRC / "include"),
    ]
    for src in sorted(SRC.rglob("*.c")):
        obj = BUILD / (src.stem + ".o")
        run([clang] + cflags + ["-c", src, "-o", obj])
        objs.append(obj)
    nasm = find_tool("nasm")
    for asm in sorted(SRC.rglob("*.asm")):
        obj = BUILD / (asm.stem + ".o")
        run([nasm, "-f", "elf32", "-o", obj, asm])
        objs.append(obj)


def link_kernel(lld, objcopy, readelf, objs):
    objs.sort(key=lambda p: 0 if p.name == "start.o" else 1)
    elf = BUILD / "kernel.elf"
    run([lld, "-m", "elf_i386", "-T", BOOT / "linker.ld",
         "--gc-sections", "-o", elf] + objs)
    hdr = run([readelf, "-h", elf])
    if "Entry point address:" not in hdr or "0x10000" not in hdr:
        raise SystemExit("Kernel entry point is wrong:\n" + hdr)
    binary = BUILD / "kernel.bin"
    run([objcopy, "-O", "binary", elf, binary])
    size = binary.stat().st_size
    sectors = math.ceil(size / 512) + 4
    if sectors > (FS_LBA - KERNEL_LBA):
        raise SystemExit("Kernel too big for reserved disk area")
    print("  kernel: %d bytes (%d sectors)" % (size, sectors))
    return binary, sectors


def build_bootloader(nasm, kernel_sectors):
    defines = [
        "-DKERNEL_SECTORS=%d" % kernel_sectors,
        "-DDISK_SECTORS=%d" % DISK_SECTORS,
        "-DKERNEL_LBA=%d" % KERNEL_LBA,
        "-DFS_LBA=%d" % FS_LBA,
    ]
    stage1 = BUILD / "stage1.bin"
    run([nasm, "-f", "bin"] + defines + ["-o", stage1, BOOT / "stage1.asm"])
    if stage1.stat().st_size != 512:
        raise SystemExit("stage1 must be exactly 512 bytes")
    if stage1.read_bytes()[-2:] != b"\x55\xaa":
        raise SystemExit("stage1 missing MBR signature")
    stage2 = BUILD / "stage2.bin"
    run([nasm, "-f", "bin"] + defines + ["-o", stage2, BOOT / "stage2.asm"])
    data = stage2.read_bytes()
    if len(data) > STAGE2_SECTORS * 512:
        raise SystemExit("stage2 too big: %d bytes" % len(data))
    return stage1, stage2


def build_disk(stage1, stage2, kernel_bin):
    img = bytearray(DISK_SECTORS * 512)
    img[0:512] = stage1.read_bytes()
    img[512:512 + stage2.stat().st_size] = stage2.read_bytes()
    kdata = kernel_bin.read_bytes()
    off = KERNEL_LBA * 512
    img[off:off + len(kdata)] = kdata
    (BUILD / "blackos.raw").write_bytes(img)
    flat = DIST / "blackos-flat.vmdk"
    flat.write_bytes(img)
    print("  disk:  %d MiB, kernel @ LBA %d, bFS @ LBA %d"
          % (DISK_SECTORS * 512 // (1024 * 1024), KERNEL_LBA, FS_LBA))
    return flat


def build_vmdk():
    cylinders = math.ceil(DISK_SECTORS / (16 * 63))
    text = f"""# Disk DescriptorFile
version=1
encoding="UTF-8"
CID=1a2b3c4d
parentCID=ffffffff
createType="monolithicFlat"

# Extent description - hard disk, not floppy
RW {DISK_SECTORS} FLAT "blackos-flat.vmdk" 0

# The Disk Data Base
ddb.adapterType = "ide"
ddb.geometry.cylinders = "{cylinders}"
ddb.geometry.heads = "16"
ddb.geometry.sectors = "63"
ddb.virtualHWVersion = "14"
"""
    (DIST / "blackos.vmdk").write_text(text, encoding="utf-8")


def build_vmx():
    text = f"""#!/usr/bin/vmware
.encoding = "UTF-8"
config.version = "8"
virtualHW.version = "14"
displayName = "blackOS"
guestOS = "other"
uuid.action = "create"
memsize = "128"
numvcpus = "1"

# Hard disk: stage1 MBR -> stage2 -> kernel (no floppy device)
ide0:0.present = "TRUE"
ide0:0.fileName = "blackos.vmdk"
ide0:0.deviceType = "disk"
ide0:0.startConnected = "TRUE"
floppy0.present = "FALSE"
ide1:0.present = "FALSE"

# Kernel log mirrored to blackos-serial.log in this folder
serial0.present = "TRUE"
serial0.fileType = "file"
serial0.fileName = "blackos-serial.log"
serial0.startConnected = "TRUE"
serial0.autodetect = "FALSE"
serial0.yieldOnMsrRead = "TRUE"

# The driver requires E1000 (VMware default may be vmxnet3)
ethernet0.present = "TRUE"
ethernet0.connectionType = "nat"
ethernet0.virtualDev = "e1000"
ethernet0.addressType = "generated"
ethernet0.startConnected = "TRUE"

usb.present = "FALSE"
sound.present = "FALSE"
tools.syncTime = "TRUE"
"""
    (DIST / "blackos.vmx").write_text(text, encoding="utf-8")


def verify():
    ok = True
    def check(cond, msg):
        nonlocal ok
        print(("  [ OK ] " if cond else "  [FAIL] ") + msg)
        ok = ok and cond

    s1 = BUILD / "stage1.bin"
    d = s1.read_bytes() if s1.exists() else b""
    check(len(d) == 512, "stage1 is 512 bytes")
    check(d[-2:] == b"\x55\xaa", "stage1 MBR signature")
    check(d[446] == 0x80 and d[450] == 0x83, "active hard-disk partition")

    s2 = BUILD / "stage2.bin"
    check(s2.exists() and s2.stat().st_size <= 8192, "stage2 fits 16 sectors")

    elf = BUILD / "kernel.elf"
    if elf.exists():
        entry = int.from_bytes(elf.read_bytes()[24:28], "little")
        check(entry == 0x10000, "kernel entry at 0x10000")

    raw = BUILD / "blackos.raw"
    check(raw.exists() and raw.stat().st_size == 131072 * 512,
          "64 MiB hard-disk image")

    vmdk = DIST / "blackos.vmdk"
    if vmdk.exists():
        t = vmdk.read_text()
        check('RW 131072 FLAT "blackos-flat.vmdk" 0' in t, "VMDK hard-disk extent")
        check((DIST / "blackos-flat.vmdk").exists(), "VMDK flat extent")

    vmx = DIST / "blackos.vmx"
    if vmx.exists():
        t = vmx.read_text()
        check('ide0:0.fileName = "blackos.vmdk"' in t, "VMX boots from VMDK")
        check('ethernet0.virtualDev = "e1000"' in t, "VMX uses E1000")
        check('floppy0.present = "FALSE"' in t, "no floppy device")

    log = DIST / "blackos-serial.log"
    if log.exists():
        text = log.read_text(errors="replace")
        bad = [l for l in text.splitlines()
               if any(x in l.upper() for x in ("PANIC", "ERROR", "ASSERTION"))]
        check(not bad, "serial log clean (%d lines)" % len(text.splitlines()))
        for l in bad[:5]:
            print("        " + l)
    return ok


def main():
    args = set(sys.argv[1:])
    if "clean" in args:
        clean()
        print("clean: build/ and dist/ reset")
        return
    if "check" in args:
        raise SystemExit(0 if verify() else 1)

    BUILD.mkdir(parents=True, exist_ok=True)
    DIST.mkdir(parents=True, exist_ok=True)
    print("[1/5] toolchain")
    clang = find_tool("clang")
    lld = find_tool("ld.lld")
    objcopy = find_tool("llvm-objcopy")
    readelf = find_tool("llvm-readelf")
    nasm = find_tool("nasm")
    print("  clang=%s\n  ld.lld=%s\n  nasm=%s" % (clang, lld, nasm))

    print("[2/5] kernel")
    objs = []
    compile_kernel(clang, objs)
    kernel_bin, sectors = link_kernel(lld, objcopy, readelf, objs)

    print("[3/5] bootloader (kernel sectors=%d)" % sectors)
    stage1, stage2 = build_bootloader(nasm, sectors)

    print("[4/5] hard disk image")
    build_disk(stage1, stage2, kernel_bin)
    build_vmdk()
    build_vmx()

    print("[5/5] verification")
    if not verify():
        raise SystemExit("verification failed")
    print("\nBUILD OK -> dist/blackos.vmdk + dist/blackos.vmx (open the .vmx in VMware)")


if __name__ == "__main__":
    main()
