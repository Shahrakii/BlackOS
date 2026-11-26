; void switch_context(u32 *old_esp, u32 new_esp)
BITS 32
SECTION .text
GLOBAL switch_context
switch_context:
    push ebp
    push ebx
    push esi
    push edi
    mov ecx, [esp + 20]        ; old_esp pointer
    mov edx, [esp + 24]        ; new_esp
    mov [ecx], esp
    mov esp, edx
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
