; 50DBB9 keeps the descriptor in nonvolatile RBX. Only the guarded
; 50DBD5 call is allowed to use it. Preserve the caller's entire frame.
EXTERN AccumSample:PROC
.code
AccumRead PROC
    mov r8, rbx
    mov r9, [rsp]
    jmp AccumSample
AccumRead ENDP
END
