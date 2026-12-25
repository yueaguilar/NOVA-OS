BITS 32

section .text

extern interrupt_handler

global isr_common_stub
global isr_stub_table

%macro ISR_NOERR 1
global isr%1
isr%1:
    push dword 0
    push dword %1
    jmp isr_common_stub
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push dword %1
    jmp isr_common_stub
%endmacro

; Excepciones del procesador.
ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_NOERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_NOERR 29
ISR_NOERR 30
ISR_NOERR 31

; Interrupciones de hardware.
%assign i 32
%rep 16
    ISR_NOERR i
    %assign i i+1
%endrep

%assign i 48
%rep 80
    ISR_NOERR i
    %assign i i+1
%endrep

%assign i 128
%rep 1
    ISR_NOERR i
    %assign i i+1
%endrep

%assign i 129
%rep 127
    ISR_NOERR i
    %assign i i+1
%endrep

; Rutina común.
isr_common_stub:
    pusha
    cld

    push esp
    call interrupt_handler
    add esp, 4

    ; El handler puede seleccionar otro marco, ubicado en otra pila.
    mov esp, eax

    popa

    add esp, 8
    iretd

; Tabla de direcciones para cargar la IDT.
section .rodata
align 4

isr_stub_table:
%assign i 0
%rep 256
    dd isr%+i
    %assign i i+1
%endrep
