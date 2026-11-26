; blackOS - stage 1 bootloader (MBR, 512 bytes)
; Loads stage 2 from LBA 1 into 0x7E00 and jumps to it.
BITS 16
ORG 0x7C00

%ifndef DISK_SECTORS
%define DISK_SECTORS 131072
%endif

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov [boot_drive], dl        ; preserve BIOS boot drive locally
    mov [0x07A0], dl           ; fixed handoff byte for stage 2
    sti

    mov si, msg_boot
    call puts
    mov si, bar1_empty
    call puts

    ; reset disk controller
    xor ax, ax
    mov dl, [boot_drive]
    int 0x13
    jc reset_error

    ; extended (LBA) read: 16 sectors from LBA 1 to 0000:7E00
    mov word [dap.size], 0x10
    mov word [dap.count], 16
    mov word [dap.offset], 0x7E00
    mov word [dap.segment], 0x0000
    mov dword [dap.lba_low], 1
    mov dword [dap.lba_high], 0
    xor al, al
    mov ah, 0x42
    mov si, dap
    mov dl, [boot_drive]
    int 0x13
    jc read_error

    mov si, bar1_full
    call puts
    jmp 0x0000:0x7E00

reset_error:
read_error:
disk_error:
    mov si, msg_disk_err
    call puts
.hang:
    hlt
    jmp .hang

puts:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    mov bx, 0x0007
    int 0x10
    jmp puts
.done:
    ret

msg_boot      db "blackOS bootloader v0.1", 13, 10, 0
bar1_empty    db "  [1/3] stage1 -> stage2 [........]", 13, 0
bar1_full     db "  [1/3] stage1 -> stage2 [########]", 13, 10, 0
msg_disk_err  db " DISK ERROR", 13, 10, 0

boot_drive db 0

dap:
    .size     db 0x10
    .res      db 0x00
    .count    dw 16
    .offset   dw 0x7E00
    .segment  dw 0x0000
    .lba_low  dd 1
    .lba_high dd 0

    TIMES 446-($-$$) db 0
    ; partition table entry 0 - whole disk, active
    db 0x80                 ; bootable
    db 0x00, 0x02, 0x00     ; CHS start (unused, LBA used)
    db 0x83                 ; Linux-type partition
    db 0x00, 0x00, 0x00     ; CHS end
    dd 1                    ; LBA start
    dd DISK_SECTORS - 1     ; whole hard disk except MBR sector
    TIMES 510-($-$$) db 0
    dw 0xAA55
