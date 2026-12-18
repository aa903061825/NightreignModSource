"""Player-visible copy rules that a file can decide.

FAIL only for explicit written rules; native-style observations are WARN.
Callers lint only text that is new or changed relative to the frozen base,
so native and already accepted entries are never re-judged here.
"""
from __future__ import annotations

import re

EFFECT_VERB = re.compile(r'(提升|提高|强化|增加|降低|减轻|减少|恢复|累积|发动|产生|追加|附加|削减|获得|变为|加快|延长)')
CONDITION = re.compile(r'(时|后|期间|当)')
SENTENCE_PUNCT = re.compile(r'[，,。；;！!？?]')
ARTS_PREFIX = re.compile(r'^\s*(专用战技|战技)\s*[：:]', re.M)


def _lines(text: str) -> list[str]:
    return [line for line in text.replace('\r\n', '\n').split('\n') if line.strip()]


def affix_name(name: str | None) -> list[tuple[str, str]]:
    """AttachEffectName of a new ERR weapon intrinsic affix."""
    if not name:
        return []
    if SENTENCE_PUNCT.search(name) or (CONDITION.search(name) and EFFECT_VERB.search(name)):
        return [('FAIL', f'固有词条名「{name}」写成了效果句；ERR 武器新增固有词条用独特短名'
                         '（如永夜之锋、蛇心、堕火），从武器自身 ERR 说明取名词，效果只写 Info；'
                         '简单效果用冲刺攻击+、跳跃攻击+、战技消耗- 等标准名')]
    return []


def affix_info(info: str | None) -> list[tuple[str, str]]:
    """AttachEffectInfo: explicit 3E rules for ability/affix descriptions."""
    if not info:
        return []
    issues = []
    if '刷新' in info or '再次触发' in info:
        issues.append(('FAIL', '词条说明写了刷新逻辑（“刷新”“再次触发”）；玩家说明不写刷新逻辑（通用）'))
    if info.rstrip().endswith(('。', '.')):
        issues.append(('FAIL', '词条说明末尾带句号；能力与词条说明末尾不加句号'))
    if '%' in info or '％' in info:
        issues.append(('FAIL', '词条说明显示了百分比；玩家说明默认不写百分比'))
    if len(_lines(info)) > 2:
        issues.append(('WARN', f'词条说明 {len(_lines(info))} 行；目标是正常字号一至两行'))
    return issues


def arts_caption(text: str | None) -> list[tuple[str, str]]:
    if text and ARTS_PREFIX.search(text):
        return [('FAIL', '战技说明带“专用战技：XX”／“战技：XX”前缀；战技说明直接写正文')]
    return []


def arts_info(text: str | None) -> list[tuple[str, str]]:
    """NR native ArtsInfo (101/205/700/1191) is one line without a final period."""
    if not text:
        return []
    issues = []
    if len(_lines(text)) > 1:
        issues.append(('WARN', 'ArtsInfo 有硬换行；NR 原生 ArtsInfo 为一行'))
    if text.rstrip().endswith(('。', '.')):
        issues.append(('WARN', 'ArtsInfo 末尾带句号；NR 原生 ArtsInfo 末尾无句号'))
    return issues


def lint_changed(rep, check: str, owner: str, current: dict, before: dict, fields: dict) -> None:
    """Lint each field whose text is new or differs from the base text.

    fields maps FMG name -> lint function.
    """
    for fmg, lint in fields.items():
        text = (current or {}).get(fmg)
        if not text or text == (before or {}).get(fmg):
            continue
        for level, message in lint(text):
            rep.add(level, check, owner, f'{fmg}：{message}', text=text)
