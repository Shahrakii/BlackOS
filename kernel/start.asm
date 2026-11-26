; blackOS kernel entry (called by stage 2 with EAX = boot info pointer)
BITS 32
SECTION .text
GLOBAL _start
EXTERN kernel_main
EXTERN _bss_start
EXTERN _bss_end

_start:
    mov eax, [0x07A4]          ; boot-info pointer from stage 2
    mov [boot_info_ptr], eax
    mov esp, 0x00300000          ; above the kernel heap
    cld

    ; zero BSS
    mov edi, _bss_start
    mov ecx, _bss_end
    sub ecx, edi
    shr ecx, 2
    xor eax, eax
    rep stosd

    ; be certain all flat data segments are kernel data (0x10)
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    call kernel_main
.hang:
    hlt
    jmp .hang

SECTION .data
GLOBAL boot_info_ptr
boot_info_ptr: dd 0
