"""Closed Lua 5.1 literal tables for opt-in HKS_GLOBALS replay.

No Lua evaluation is used. Positional fields and literal string/number/boolean
keys are supported; calls, expressions, references, duplicate effective keys
and ambiguous syntax are rejected. The older static-table contract is unchanged.
"""
from __future__ import annotations
import math
import re


def _string(source: str) -> bytes:
    long = re.fullmatch(r'\[(=*)\[(.*)\]\1\]', source, re.S)
    if long:
        text = long[2].replace('\r\n', '\n').replace('\r', '\n')
        return (text[1:] if text.startswith('\n') else text).encode('utf-8')
    if len(source) < 2 or source[0] not in ('\"', "'") or source[-1] != source[0]:
        raise ValueError('LITERAL_TABLE: invalid quoted string')
    text = source[1:-1]; result = []; i = 0
    escapes = {'a':'\a','b':'\b','f':'\f','n':'\n','r':'\r','t':'\t','v':'\v',
               '\\':'\\','\"':'\"',"'":"'"}
    while i < len(text):
        c = text[i]; i += 1
        if c != '\\':
            if c in '\r\n': raise ValueError('LITERAL_TABLE: unescaped line break')
            result.append(c.encode('utf-8')); continue
        if i == len(text): raise ValueError('LITERAL_TABLE: unterminated escape')
        c = text[i]; i += 1
        if c in escapes: result.append(escapes[c].encode('utf-8'))
        elif c.isascii() and c.isdigit():
            digits = c
            while len(digits) < 3 and i < len(text) and text[i].isascii() and text[i].isdigit():
                digits += text[i]; i += 1
            value = int(digits)
            if value > 255: raise ValueError('LITERAL_TABLE: decimal escape exceeds byte range')
            result.append(bytes((value,)))
        elif c in '\r\n':
            if c == '\r' and i < len(text) and text[i] == '\n': i += 1
            result.append(b'\n')
        else: raise ValueError('LITERAL_TABLE: unsupported Lua 5.1 escape')
    return b''.join(result)


def closed_literal_table_tokens(parser, source):
    """Return normalized source tokens only after validating the entire table."""
    if source is None: return None
    if not isinstance(source, str): raise ValueError('LITERAL_TABLE: source must be text or absent')
    tokens = parser.lex_hks(source)
    if not tokens or len(tokens) > 200000 or tokens[0].value != '{':
        raise ValueError('LITERAL_TABLE: bounded table constructor required')
    position = 0

    def peek(offset=0):
        at = position + offset
        return tokens[at].value if at < len(tokens) else None

    def take(wanted):
        nonlocal position
        if peek() != wanted: raise ValueError('LITERAL_TABLE: expected ' + wanted)
        position += 1

    def literal(depth, permit_table=True):
        nonlocal position
        if depth > 64 or position >= len(tokens):
            raise ValueError('LITERAL_TABLE: incomplete or excessively nested value')
        token = tokens[position]
        if token.value == '{':
            if not permit_table: raise ValueError('LITERAL_TABLE: table key is not a scalar literal')
            table(depth + 1); return ('table', None)
        position += 1
        if token.kind == 'string': return ('string', _string(token.value))
        if token.value in ('true', 'false'): return ('boolean', token.value == 'true')
        if token.value == 'nil': return ('nil', None)
        number = token.value
        if number == '-':
            if position >= len(tokens): raise ValueError('LITERAL_TABLE: missing numeric literal')
            number += tokens[position].value; position += 1
        if re.fullmatch(r'-?0[xX][0-9A-Fa-f]+', number): value = float(int(number, 16))
        elif re.fullmatch(r'-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?', number):
            value = float(number)
        else: raise ValueError('LITERAL_TABLE: calls, expressions or references are not literal values')
        if not math.isfinite(value): raise ValueError('LITERAL_TABLE: non-finite number')
        return ('number', value)

    def table(depth):
        nonlocal position
        take('{'); keys = set(); sequence = 1
        while peek() != '}':
            if position >= len(tokens): raise ValueError('LITERAL_TABLE: unclosed table')
            if tokens[position].kind == 'ident' and peek(1) == '=':
                key = ('string', tokens[position].value.encode('utf-8')); position += 2
            elif peek() == '[':
                position += 1; key = literal(depth, False)
                if key[0] == 'nil': raise ValueError('LITERAL_TABLE: nil key is invalid')
                take(']'); take('=')
            else:
                key = ('number', float(sequence)); sequence += 1
            if key in keys: raise ValueError('LITERAL_TABLE: duplicate effective key')
            keys.add(key); literal(depth)
            if peek() in (',', ';'): position += 1
            elif peek() != '}': raise ValueError('LITERAL_TABLE: field separator required')
        take('}')

    table(0)
    if position != len(tokens): raise ValueError('LITERAL_TABLE: trailing executable tokens')
    return [(token.kind, token.value) for token in tokens]
