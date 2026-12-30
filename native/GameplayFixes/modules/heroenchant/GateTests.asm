.code
; int RunGate(void* code, int category, int startDummy)
RunGate PROC
    push rbx
    push rsi
    sub rsp, 28h
    mov esi, edx
    mov ebx, r8d
    call rcx
    add rsp, 28h
    pop rsi
    pop rbx
    ret
RunGate ENDP
END
