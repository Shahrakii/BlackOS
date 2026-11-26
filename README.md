# blackOS

A small terminal-only OS written from scratch. It boots from a hard-disk VMDK
in VMware Workstation (no floppy, no UEFI, no external libraries).

## Build

```powershell
python build.py
```

Outputs: `build/` (objects, kernel binary, raw disk) and `dist/` with:

- `blackos.vmdk` + `blackos-flat.vmdk` — 64 MiB hard disk
- `blackos.vmx` — VMware config (IDE disk, E1000 NAT, COM1 log)

`python build.py clean` resets both folders. `python build.py check` re-runs
the image checks and scans `dist/blackos-serial.log`.

## Run

Open `dist/blackos.vmx` in VMware Workstation and power on.

Login:

```
root / toor
user / user
```

Use `passwd` to change a password. Settings live in `/etc/` on the VMDK.

## Shell

```
help ls cd pwd cat echo mkdir rm cp mv touch clear edit grep head tail wc
date uname free df ps top dmesg ifconfig ip ping netstat arp lspci sysinfo
env export history passwd reboot shutdown sleep mount
```

Supports pipes (`|`), redirection (`> >> <`), `;`, `$VARS`, quotes, history
and tab completion. `edit <file>` opens a nano-style editor (Ctrl+O save,
Ctrl+X exit).

## Layout

```
boot/    BIOS MBR and stage 2 loader
kernel/  kernel, drivers, memory, filesystem, network, shell, editor
build.py builds the images
```

Disk: LBA 0 MBR, LBA 1 stage 2, LBA 64 kernel, LBA 2048 bFS filesystem.
The kernel provides GDT/IDT, paging, a heap, preemptive tasks, ATA, E1000,
ARP/IPv4/ICMP/UDP/DHCP and a `/proc` filesystem.
