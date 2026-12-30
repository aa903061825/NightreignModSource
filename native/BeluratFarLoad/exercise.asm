; Run a tiny in-memory fixture at the actual two COMISS sites.
; RCX=site, EDX=key, R8D=distance squared bits, R9D=vanilla limit squared bits.
option casemap:none
.code
PUBLIC Exercise
Exercise PROC
    sub rsp, 0A0h
    movups [rsp+80h], xmm10
    movups [rsp+90h], xmm12
    movd xmm1, r8d
    movd xmm10, r9d
    movd xmm12, r9d
    mov dword ptr [rsp+70h], edx
    mov dword ptr [rsp+34h], edx
    mov dword ptr [rsp+40h], 03c2a2500h  ; unresolved candidate key
    mov dword ptr [rsp+44h], 0
    mov r10d, 0ABCDEFh
    call rcx
    movzx eax, al
    movd r11d, xmm1
    cmp r11d, r8d
    jne bad
    cmp r10d, 0ABCDEFh
    jne bad
    cmp [rsp+70h], edx
    jne bad
    cmp [rsp+34h], edx
    je done
bad:
    mov eax, 99
done:
    movups xmm10, [rsp+80h]
    movups xmm12, [rsp+90h]
    add rsp, 0A0h
    ret
Exercise ENDP
END

