"""Read weapon special-category comparisons and indexed literal table keys.

Uses the maintained HKS lexer; comments and strings never reserve categories.
The result is conservative static occupancy, not a gameplay reachability proof.
"""
from pathlib import Path
import argparse
import json
import re
import sys


def category_identities(text):
    parser_root = Path(__file__).resolve().parents[1] / 'HksSemanticAdapter'
    if str(parser_root) not in sys.path:
        sys.path.insert(0, str(parser_root))
    import SourceFunctionPatch as source
    import HksSemanticAdapter as parser
    tokens, declarations = source.parse(text)
    values = [t.value for t in tokens]
    declarations = [d for d in declarations if d['parentFunctionId'] is None]
    scopes = {'<chunk>': (0, len(tokens), [])}
    scopes.update({d['name']: (d['bodyStartIndex'], d['endIndex'], d['parameters'])
                   for d in declarations})
    scope_at = ['<chunk>'] * len(tokens)
    for name, (start, end, _) in scopes.items():
        if name != '<chunk>':
            scope_at[start:end+1] = [name] * (end+1-start)
    tainted = {name: set() for name in scopes}
    returning = set()

    def special(expr, name):
        return ('GetEquipWeaponSpecialCategoryNumber' in expr or
                any(v in tainted[name] or v in tainted['<chunk>'] for v in expr) or
                any(expr[i] in returning and expr[i+1] == '('
                    for i in range(len(expr)-1)))

    def line_end(i):
        j = i
        while j < len(tokens) and tokens[j].line == tokens[i].line and values[j] not in ('then', ';', 'end'):
            j += 1
        return j

    for _ in range(len(scopes)+8):
        before = (sum(map(len, tainted.values())), len(returning))
        for i, token in enumerate(tokens):
            name = scope_at[i]
            if token.kind == 'ident' and i+1 < len(tokens) and values[i+1] == '=':
                if special(values[i+2:line_end(i+2)], name):
                    tainted[name].add(token.value)
            if token.value == 'return' and name != '<chunk>':
                expr = values[i+1:line_end(i+1)]
                if not any(v in ('==', '~=', '<', '>', '<=', '>=') for v in expr) and special(expr, name):
                    returning.add(name)
            if token.value in scopes and i+1 < len(tokens) and values[i+1] == '(':
                # Function declaration headers are not invocations.
                if i and values[i-1] == 'function':
                    continue
                end = parser.matching_index(tokens, i+1, '(', ')')
                args = []; start = i+2; depth = 0
                for j in range(start, end+1):
                    if j == end or values[j] == ',' and depth == 0:
                        args.append(values[start:j]); start = j+1
                    elif values[j] in ('(', '[', '{'): depth += 1
                    elif values[j] in (')', ']', '}'): depth -= 1
                for param, arg in zip(scopes[token.value][2], args):
                    if special(arg, name):
                        tainted[token.value].add(param)
        if before == (sum(map(len, tainted.values())), len(returning)):
            break

    evidence = {}; indexed = set(); literal_keys = {}
    def add(value, kind, token):
        if 0 <= value <= 65535:
            evidence.setdefault(value, []).append({'kind': kind, 'line': token.line})
    for i, token in enumerate(tokens):
        if token.value in ('==', '~='):
            left = i-1
            while left >= 0 and tokens[left].line == token.line and values[left] not in ('if', 'elseif', 'and', 'or', 'return', ';'):
                left -= 1
            right = line_end(i+1)
            if i+1 < len(tokens) and re.fullmatch(r'\d+', values[i+1]) and special(values[left+1:i], scope_at[i]):
                add(int(values[i+1]), 'SPECIAL_CATEGORY_COMPARISON', token)
            if i and re.fullmatch(r'\d+', values[i-1]) and special(values[i+1:right], scope_at[i]):
                add(int(values[i-1]), 'SPECIAL_CATEGORY_COMPARISON', token)
        if token.kind != 'ident' or i+1 >= len(tokens):
            continue
        if values[i+1] == '[':
            end = parser.matching_index(tokens, i+1, '[', ']')
            if special(values[i+2:end], scope_at[i]): indexed.add(token.value)
            if end == i+3 and re.fullmatch(r'\d+', values[i+2]) and end+1 < len(tokens) and values[end+1] == '=':
                literal_keys.setdefault(token.value, []).append((int(values[i+2]), token))
        if values[i+1:i+3] == ['=', '{']:
            end = parser.matching_index(tokens, i+2, '{', '}'); depth = 0
            for j in range(i+3, end):
                if values[j] == '{': depth += 1
                elif values[j] == '}': depth -= 1
                elif depth == 0 and values[j] == '[' and j+3 < end and values[j+2:j+4] == [']', '='] and re.fullmatch(r'\d+', values[j+1]):
                    literal_keys.setdefault(token.value, []).append((int(values[j+1]), tokens[j]))
    for table in sorted(indexed):
        for number, token in literal_keys.get(table, []): add(number, 'SPECIAL_CATEGORY_TABLE_KEY:'+table, token)
    return {number: rows for number, rows in sorted(evidence.items())}


if __name__ == '__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('--input', required=True)
    cli.add_argument('--out', required=True)
    args = cli.parse_args()
    result = category_identities(Path(args.input).read_text(encoding='utf-8-sig'))
    Path(args.out).write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
