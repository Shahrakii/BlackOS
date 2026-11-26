; Interrupt stubs for exceptions 0-31, IRQs 32-47 and syscall 128 (int 0x80)
BITS 32
SECTION .text

%macro ISR_NOERR 1
GLOBAL isr%1
isr%1:
    push dword 0
    push dword %1
    jmp isr_common
%endmacro

%macro ISR_ERR 1
GLOBAL isr%1
isr%1:
    push dword %1
    jmp isr_common
%endmacro

%assign i 0
%rep 48
  %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17
    ISR_ERR i
  %else
    ISR_NOERR i
  %endif
%assign i i + 1
%endrep

GLOBAL isr128
isr128:
    push dword 0
    push dword 128
    jmp isr_common

EXTERN isr_handler
GLOBAL isr_common
isr_common:
    pusha
    push ds
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp
    call isr_handler
    add esp, 4
    pop ds
    popa
    add esp, 8
    iretd
