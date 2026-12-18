"""Build the stat changes and compare them with the two card recipes."""
import json
from pathlib import Path

INFLICT = ['poisonInflictRate', 'diseaseInflictRate', 'bloodInflictRate', 'curseInflictRate', 'frostInflictRate', 'sleepInflictRate', 'madnessInflictRate']
ATK = ['physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate']
MARIKA = ['addWillpowerStatus', 'addMagicStatus', 'addFaithStatus', 'addLuckStatus']
RADAGON = ['addLifeForceStatus', 'addEndureStatus', 'addStrengthStatus', 'addDexterityStatus']
SP = {}   # id -> {field: (before, after)}
SP[8972196] = {f: (1.07, 1.08) for f in INFLICT}
SP[8972197] = {f: (1.11, 1.12) for f in ATK}
SP[8973050] = {'ultimateArtGauge': (2.0, 3.0)}
SP[8973051] = {'ultimateArtGauge': (0.66, 0.99)}
for k, (b, a) in enumerate([(3, 5), (6, 10), (9, 15)]):
    SP[8972000 + k] = {f: (b, a) for f in MARIKA}
    SP[8972010 + k] = {f: (b, a) for f in RADAGON}
for b in range(5):
    m = 1 << b
    SP[8973052 + b] = {'changeHpPoint': (-30 * m, 0), 'changeMpPoint': (-8 * m, 0), 'changeStaminaPoint': (-20 * m, 0),
                       'changeHpRate': (0, -10 * m), 'changeMpRate': (0, -10 * m), 'changeStaminaRate': (0, -25 * m)}
PB = {8972196: (7, 8), 8972197: (11, 12), 8972198: (2, 3)}
for k, (b, a) in enumerate([(3, 5), (6, 10), (9, 15)]):
    PB[8972000 + k] = (b, a); PB[8972010 + k] = (b, a)

def check(effect, effects, buffs):
    rows = [dict(param="SpEffectParam", rowId=i, field=f, expected=b, value=a)
            for i, changes in effects.items() for f, (b, a) in changes.items()]
    rows.extend(dict(param="PermanentBuffParam", rowId=i, field="numericValue", expected=b, value=a)
                for i, (b, a) in buffs.items())
    def key(r):
        return r["param"], r["rowId"], r["field"]
    plan = json.loads(Path(__file__).with_name(effect + ".json").read_text("utf-8"))
    assert sorted(rows, key=key) == sorted(plan["patches"], key=key), effect
    print(effect, len(rows))

check("card_strength", SP, PB)
SP = {}   # id -> {field: (before, after)}
for k, (b, a) in enumerate([(5, 3), (10, 6), (15, 9)]):
    SP[8972000 + k] = {f: (b, a) for f in MARIKA}
    SP[8972010 + k] = {f: (b, a) for f in RADAGON}
PB = {}
for k, (b, a) in enumerate([(5, 3), (10, 6), (15, 9)]):
    PB[8972000 + k] = (b, a); PB[8972010 + k] = (b, a)

check("brand", SP, PB)
