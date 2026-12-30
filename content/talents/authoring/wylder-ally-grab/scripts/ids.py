"""深渊投技的动作、行为与特效编号。"""
import json, sys; from pathlib import Path
SP=1267020          # SpEffectParam 1267020..1267029: 020 node, 021 ready, 022 hooked ally on its way
SHOT=1267063        # Bullet, AtkParam_Pc: 063 fuse, 064 landing blast
JUDGE=880           # BehaviorParam_PC 700000880 (TAE judge 7880)
FX=1269900          # FXR 1269900..1269911 (preview-r2/fx)
TYPES=[*range(1,7),*range(9,22),*range(24,29)]; TRAILS=(FX+7,FX+8,FX+9); VAR=[i+9000+1000*t for t in TYPES for i in TRAILS]
FXM=98700           # members of the effect archive (+400000 for the resource lists): 12 + 72
CLIP=500050         # a318_500050
