; blackOS - stage 2 bootloader
; Runs at 0x7E00, probes hardware, loads the kernel to 0x10000,
; switches to 32-bit protected mode and hands off.
BITS 16
ORG 0x7E00

BOOT_INFO   equ 0x9000
E820_BUF    equ 0x9200
VBE_BUF     equ 0x9800

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 512
%endif
%ifndef DISK_SECTORS
%define DISK_SECTORS 131072
%endif
%ifndef KERNEL_LBA
%define KERNEL_LBA 64
%endif
%ifndef FS_LBA
%define FS_LBA 2048
%endif
%define CHUNKS ((KERNEL_SECTORS + 15) / 16)

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov dl, [0x07A0]           ; drive number handed off by stage 1
    mov [boot_drive], dl
    sti
    cld
    mov word [cursor], 160        ; row 2, column 0

    mov si, msg_s2
    call puts

    ; ---- memory detection progress ---------------------------------
    mov si, bar2_empty
    call puts
    call detect_memory
    mov si, bar2_full
    call puts

    ; ---- VBE / display probe ---------------------------------------
    call probe_vbe

    ; ---- kernel load progress --------------------------------------
    mov si, bar3_start
    call puts
    call load_kernel
    jc load_failed
    mov si, bar3_end
    call puts

    ; fill boot information block
    mov dword [BOOT_INFO + 0x00], 0x424C4143   ; 'BLAC'
    mov dword [BOOT_INFO + 0x10], E820_BUF
    movzx eax, word [e820_count]
    mov dword [BOOT_INFO + 0x0C], eax
    mov dword [BOOT_INFO + 0x30], KERNEL_SECTORS
    mov dword [BOOT_INFO + 0x34], DISK_SECTORS
    mov dword [BOOT_INFO + 0x38], FS_LBA        ; bFS superblock LBA

    ; ---- enable A20 (required for addresses above 1 MiB) ------------
    cli
    mov al, 0xAD
    out 0x64, al                   ; disable keyboard
    mov al, 0xD0
    out 0x64, al
    in al, 0x60
    or al, 0x02
    mov ah, al
    mov al, 0xD1
    out 0x64, al                   ; write output port
    mov al, ah
    out 0x60, al                   ; A20 enabled
    mov al, 0xAE
    out 0x64, al                   ; re-enable keyboard

    ; ---- protected mode handoff ------------------------------------
    lgdt [gdtr]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword 0x08:pmode

load_failed:
    mov si, msg_load_err
    call puts
.hang:
    hlt
    jmp .hang

; --------------------------------------------------------------------
detect_memory:
    ; E820 map - BIOS writes to ES:DI, so ES must be 0 here
    xor ax, ax
    mov es, ax
    mov word [e820_count], 0
    mov di, E820_BUF
    xor ebx, ebx
.e820_loop:
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 20
    int 0x15
    jc .e820_done
    cmp eax, 0x534D4150
    jne .e820_done
    add di, 20
    inc word [e820_count]
    test ebx, ebx
    jz .e820_done
    cmp di, E820_BUF + (32*20)
    jae .e820_done
    jmp .e820_loop
.e820_done:
    ; E801 fallback / supplement
    mov ax, 0xE801
    int 0x15
    jc .mem_done
    mov word [BOOT_INFO + 0x04], ax
    test bx, bx
    jnz .use_bx
    mov ax, cx
    mov bx, 64
    mul bx
    mov dword [BOOT_INFO + 0x08], eax
    jmp .mem_done
.use_bx:
    movzx eax, bx
    mov dword [BOOT_INFO + 0x08], eax
.mem_done:
    ret

; --------------------------------------------------------------------
probe_vbe:
    xor ax, ax
    mov es, ax
    mov ax, 0x4F00
    mov di, VBE_BUF
    int 0x15
    cmp ax, 0x004F
    jne .no_vbe
    mov eax, [di]
    cmp eax, 0x41534556            ; "VESA"
    jne .no_vbe
    mov dword [BOOT_INFO + 0x2C], 1
    mov ax, [di + 0x12]            ; total memory in 64KiB blocks
    mov dword [BOOT_INFO + 0x28], eax
.no_vbe:
    ret

; --------------------------------------------------------------------
load_kernel:
    mov word [dap.size], 0x10
    mov word [dap.offset], 0x0000
    xor ecx, ecx
.loop:
    cmp ecx, CHUNKS
    jae .done
    ; BIOS calls may clobber segment registers - force DS/ES = 0 for DAP
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov eax, ecx
    shl eax, 4
    add eax, KERNEL_LBA
    mov [dap.lba_low], eax
    mov dword [dap.lba_high], 0
    mov ax, cx
    shl ax, 9                      ; 512 bytes per chunk
    add ax, 0x1000                 ; 0x100000 >> 4
    mov [dap.segment], ax
    mov word [dap.count], 16
    xor al, al
    mov ah, 0x42
    mov si, dap
    mov dl, [boot_drive]
    int 0x13
    jc .error
    mov al, '#'
    call putc
    inc ecx
    jmp .loop
.done:
    clc
    ret
.error:
    stc
    ret

; --------------------------------------------------------------------
putc:                             ; AL = character
    pusha
    push es
    mov bx, [cursor]
    cmp bx, 2000
    jae .wrap
    mov ax, 0xB800
    mov es, ax
    shl bx, 1
    mov ah, 0x07
    mov [es:bx], ax
    inc word [cursor]
.wrap:
    pop es
    popa
    ret

puts:
    lodsb
    test al, al
    jz .done
    call putc
    jmp puts
.done:
    ret

; --------------------------------------------------------------------
BITS 32
pmode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x00300000
    mov eax, BOOT_INFO
    mov [0x07A4], eax          ; hand boot-info pointer to kernel
    jmp 0x08:0x10000              ; far jump to kernel _start

; --------------------------------------------------------------------
BITS 16
msg_s2      db "  [2/3] stage2: probing hardware", 13, 10, 0
bar2_empty  db "         memory [........]", 13, 0
bar2_full   db "         memory [########]", 13, 10, 0
bar3_start  db "  [3/3] stage2 -> kernel   [", 0
bar3_end    db "]", 13, 10, "         handoff to 0x10000", 13, 10, 0
msg_load_err db " KERNEL LOAD ERROR", 13, 10, 0

cursor      dw 0
e820_count  dw 0
boot_drive  db 0

dap:
    .size     db 0x10
    .res      db 0x00
    .count    dw 16
    .offset   dw 0x0000
    .segment  dw 0x1000
    .lba_low  dd 64
    .lba_high dd 0

gdt:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF          ; ring0 code
    dq 0x00CF92000000FFFF          ; ring0 data
gdtr:
    dw gdtr.end - gdt - 1
    dd gdt
.end:

    TIMES 8192-($-$$) db 0
