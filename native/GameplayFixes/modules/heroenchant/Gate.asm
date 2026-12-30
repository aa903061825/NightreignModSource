; Entered from 4B45CA, inside the weapon-enchant spawner 4B42A0. ESI = wepmotionCategory of the weapon in hand,
; EBX = this entry's start dummy. Nothing is pushed and only RAX/flags change; both paths overwrite them.
EXTERN heroEnchantOriginal:QWORD
EXTERN heroEnchantNormal:QWORD
.code
HeroEnchantGate PROC
    lea eax, [rbx-3000]
    cmp eax, 6000
    jb hero
    jmp heroEnchantOriginal
hero:
    jmp heroEnchantNormal
HeroEnchantGate ENDP
END
