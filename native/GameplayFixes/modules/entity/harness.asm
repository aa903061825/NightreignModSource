option casemap:none
.code
PUBLIC RunGuardHarness
PUBLIC HarnessPresent
PUBLIC HarnessMissing
RunGuardHarness PROC FRAME
    push rbx
    .pushreg rbx
    sub rsp,20h
    .allocstack 20h
    .endprolog
    mov rax,rdx
    mov rbx,13579bdfh
    mov r8,11111111h
    mov r9,22222222h
    mov r10,33333333h
    mov r11,44444444h
    jmp rcx
HarnessPresent LABEL NEAR
    cmp r8,11111111h
    jne bad_result
    cmp r9,22222222h
    jne bad_result
    cmp r10,33333333h
    jne bad_result
    cmp r11,44444444h
    jne bad_result
    cmp rbx,rax
    jne bad_result
    cmp rcx,rax
    jne bad_result
    cmp rdx,qword ptr [rax]
    jne bad_result
    mov eax,1
    jmp finish
HarnessMissing LABEL NEAR
    test rax,rax
    jne bad_result
    cmp rbx,13579bdfh
    jne bad_result
    cmp r8,11111111h
    jne bad_result
    cmp r9,22222222h
    jne bad_result
    cmp r10,33333333h
    jne bad_result
    cmp r11,44444444h
    jne bad_result
    xor eax,eax
    jmp finish
bad_result:
    mov rax,-1
finish:
    add rsp,20h
    pop rbx
    ret
RunGuardHarness ENDP
END
