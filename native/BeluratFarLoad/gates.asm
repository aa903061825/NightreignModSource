; Win64. The native COMISS and its rejecting edge are still in place.
; CPU flags are killed at 64B700 / 64B380 before any new conditional.
option casemap:none
EXTERN Decide:PROC
EXTERN Active:DWORD
EXTERN EnterYes:QWORD
EXTERN EnterNo:QWORD
EXTERN StayYes:QWORD
EXTERN StayNo:QWORD
.code
MakeGate MACRO procname, slot, which, limit, yes, no
    LOCAL original
    PUBLIC procname
procname PROC
    cmp dword ptr [rsp+slot], 03C2A2560h
    jne original
    cmp dword ptr [Active], 0
    je original
    ; 64AEC0 pushed 7 registers and subtracted 240h. RSP is 16-aligned.
    ; Give Decide private home space. No game locals are borrowed.
    sub rsp, 0C0h
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    stmxcsr [rsp+58h]
    movaps [rsp+60h], xmm0
    movaps [rsp+70h], xmm1
    movaps [rsp+80h], xmm2
    movaps [rsp+90h], xmm3
    movaps [rsp+0A0h], xmm4
    movaps [rsp+0B0h], xmm5
    mov ecx, which
    movd edx, xmm1
    movd r8d, limit
    call Decide
    test eax, eax
    movaps xmm0, [rsp+60h]
    movaps xmm1, [rsp+70h]
    movaps xmm2, [rsp+80h]
    movaps xmm3, [rsp+90h]
    movaps xmm4, [rsp+0A0h]
    movaps xmm5, [rsp+0B0h]
    ldmxcsr [rsp+58h]
    mov r11, [rsp+50h]
    mov r10, [rsp+48h]
    mov r9, [rsp+40h]
    mov r8, [rsp+38h]
    mov rdx, [rsp+30h]
    mov rcx, [rsp+28h]
    mov rax, [rsp+20h]
    lea rsp, [rsp+0C0h]
    jz original
    jmp qword ptr [no]
original:
    jmp qword ptr [yes]
procname ENDP
ENDM
MakeGate EnterGate, 78h, 0, xmm12, EnterYes, EnterNo
MakeGate StayGate, 3Ch, 1, xmm10, StayYes, StayNo
END
