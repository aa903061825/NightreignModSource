"""English tables for EldenNR's native UI (see NativeI18n.h).

  native_i18n.py check <source dir|file>... --dict <name.en.json> [--missing-out f.json] [--unwrapped]
      Collects every key passed to T("…") / TW(L"…") / TK("…") (adjacent literals are joined), compares with the dictionary:
      missing rows, unused rows, rows whose printf % specifiers differ or whose English still has CJK. Exit 1 on missing/broken.
      TX("中文", "English"[, "日本語"]) marks one-off text with the English (and Japanese) inline (same Chinese, different meaning elsewhere).
      --unwrapped also lists Chinese literals outside T()/TW() on lines without `i18n-ignore` (or between
      `i18n-ignore-begin` / `i18n-ignore-end`).
      <name>.zh-TW.json / <name>.ja.json next to the dictionary are checked too: missing rows are listed (they fall back,
      see NativeI18n.h), rows whose % specifiers differ are broken.
  native_i18n.py gen <name.en.json> <out.h> --table <identifier>
      Writes the C++ table (inline constexpr nri::Entry identifier[]) for nri::Lookup, with the zh-TW / ja rows when present.
"""
import argparse
import json
import os
import re
import sys

CJK = re.compile('[㐀-鿿豈-﫿]')
PRINTF = re.compile(r'%(?:%|[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|j|t|L|I64|I32)?[diouxXeEfFgGaAcsSpn])')
inline_broken = []  # TX(...) whose English part still has CJK
WRAPPERS = ('T', 'TW', 'TK')  # TK: key kept untranslated in a table, translated where shown
EXTENSIONS = ('.cpp', '.h', '.hpp', '.inc', '.inl', '.cc')


def tokens(text):
    """Yields (kind, value, start, end, line) for string literals and identifiers/punctuation, skipping comments and chars."""
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == '\n':
            line += 1; i += 1; continue
        if text.startswith('//', i):
            j = text.find('\n', i); i = n if j < 0 else j; continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2); j = n if j < 0 else j + 2
            line += text.count('\n', i, j); i = j; continue
        m = re.match(r'(u8|u|U|L)?R"([^(\s]*)\(', text[i:i + 40])
        if m:
            end = text.find(')' + m.group(2) + '"', i + m.end())
            end = n if end < 0 else end + len(m.group(2)) + 2
            body = text[i + m.end():end - len(m.group(2)) - 2]
            yield ('str', body, i, end, line, m.group(1) or '')
            line += text.count('\n', i, end); i = end; continue
        m = re.match(r'(u8|u|U|L)?"', text[i:i + 3])
        if m and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == '_') or m.group(1)):
            j = i + m.end(); buf = []
            while j < n and text[j] != '"':
                if text[j] == '\\' and j + 1 < n:
                    e = text[j + 1]
                    if e == 'n': buf.append('\n'); j += 2
                    elif e == 't': buf.append('\t'); j += 2
                    elif e == 'r': buf.append('\r'); j += 2
                    elif e == '0': buf.append('\0'); j += 2
                    elif e == 'x':
                        h = re.match(r'[0-9a-fA-F]+', text[j + 2:]).group(0); buf.append(chr(int(h, 16))); j += 2 + len(h)
                    elif e == 'u':
                        buf.append(chr(int(text[j + 2:j + 6], 16))); j += 6
                    else: buf.append(e); j += 2
                    continue
                if text[j] == '\n': break
                buf.append(text[j]); j += 1
            yield ('str', ''.join(buf), i, j + 1, line, m.group(1) or '')
            i = j + 1; continue
        if c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == '\\' else 1
            i = j + 1; continue
        m = re.match(r'[A-Za-z_][A-Za-z_0-9]*', text[i:i + 64])
        if m:
            yield ('id', m.group(0), i, i + m.end(), line, ''); i += m.end(); continue
        if not c.isspace():
            yield ('punct', c, i, i + 1, line, '')
        i += 1


def scan(path):
    text = open(path, encoding='utf-8-sig').read()
    lines = text.split('\n')
    toks = list(tokens(text))
    keys, loose = [], []
    wrapped = set()
    k = 0
    while k < len(toks):
        kind, value, start, end, line, _ = toks[k]
        if kind == 'id' and value in WRAPPERS and k + 2 < len(toks) and toks[k + 1][1] == '(' and toks[k + 2][0] == 'str' \
                and not (k > 0 and toks[k - 1][1] in ('.', '>') ) and not (k > 0 and toks[k - 1][0] == 'id' and toks[k - 1][1] in ('char', 'auto', 'inline', 'wstring', 'string')):
            parts, j = [], k + 2
            while j < len(toks) and toks[j][0] == 'str':
                parts.append(toks[j][1]); wrapped.add(j); j += 1
            if j < len(toks) and toks[j][1] == ')':
                keys.append((''.join(parts), f'{path}:{line}'))
            k = j; continue
        # TX("中文", "English"): one-off text whose English depends on where it is shown (same Chinese, two meanings);
        # the English sits in the code, not in the dictionary.
        if kind == 'id' and value == 'TX' and k + 2 < len(toks) and toks[k + 1][1] == '(' and toks[k + 2][0] == 'str':
            j = k + 2
            while j < len(toks) and toks[j][0] == 'str': wrapped.add(j); j += 1
            if j < len(toks) and toks[j][1] == ',':
                j += 1; en = []
                while j < len(toks) and toks[j][0] == 'str': en.append(toks[j][1]); wrapped.add(j); j += 1
                if CJK.search(''.join(en)): inline_broken.append(f'{path}:{line}  {"".join(en)!r}')
                if j < len(toks) and toks[j][1] == ',':   # TX(zh, en, ja): the Japanese words inline too
                    j += 1
                    while j < len(toks) and toks[j][0] == 'str': wrapped.add(j); j += 1
            k = j; continue
        k += 1
    ignored, inside = set(), False
    for number, l in enumerate(lines, 1):
        if 'i18n-ignore-begin' in l: inside = True
        if inside or 'i18n-ignore' in l: ignored.add(number)
        if 'i18n-ignore-end' in l: inside = False
    for idx, t in enumerate(toks):
        if t[0] == 'str' and idx not in wrapped and CJK.search(t[1]) and not any(n in ignored for n in range(t[4], t[4] + t[1].count(chr(10)) + 1)):
            loose.append(f'{path}:{t[4]}  {t[1][:70]!r}')
    return keys, loose


def files(paths):
    for p in paths:
        if os.path.isfile(p): yield p; continue
        for dp, dns, fns in os.walk(p):
            dns[:] = [d for d in dns if d not in ('bin', 'obj', 'out', 'build')]
            for f in sorted(fns):
                if f.endswith(EXTENSIONS) and not f.endswith('I18n.generated.h'): yield os.path.join(dp, f)


OTHER = (('tw', 'zh-TW'), ('ja', 'ja'))


def siblings(path):
    """{field: rows} for the <name>.zh-TW.json / <name>.ja.json files next to <name>.en.json."""
    out = {}
    if path.endswith('.en.json'):
        for field, code in OTHER:
            p = path[:-len('.en.json')] + f'.{code}.json'
            if os.path.exists(p): out[field] = json.load(open(p, encoding='utf-8'))
    return out


def check(args):
    used, loose = {}, []
    for f in files(args.paths):
        k, l = scan(f)
        for key, where in k: used.setdefault(key, where)
        loose += l
    dictionary = json.load(open(args.dict, encoding='utf-8')) if os.path.exists(args.dict) else {}
    specs = lambda s: PRINTF.findall(s)
    missing = [k for k in used if not dictionary.get(k)]
    broken = [(k, v) for k, v in dictionary.items() if k in used and (specs(k) != specs(v) or CJK.search(v))]
    unused = [k for k in dictionary if k not in used]
    print(f'keys used: {len(used)}, dictionary rows: {len(dictionary)}, missing: {len(missing)}, unused: {len(unused)}, broken: {len(broken) + len(inline_broken)}')
    for k, v in broken: print(f'BROKEN  {k!r} -> {v!r}  ({used[k]})')
    for l in inline_broken: print('BROKEN TX ', l)
    for k in unused: print(f'UNUSED  {k!r}')
    if args.missing_out:
        json.dump({k: used[k] for k in missing}, open(args.missing_out, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
        print('missing keys written to', args.missing_out)
    else:
        for k in missing[:30]: print(f'MISSING  {k!r}  ({used[k]})')
    other_broken = 0
    for field, rows in siblings(args.dict).items():
        code = dict(OTHER)[field]
        lacking = [k for k in used if not rows.get(k)]
        bad = [(k, v) for k, v in rows.items() if k in used and v and specs(k) != specs(v)]
        print(f'[{code}] rows: {len(rows)}, missing: {len(lacking)} (fall back), unused: {sum(1 for k in rows if k not in used)}, broken: {len(bad)}')
        for k in lacking[:30]: print(f'MISSING [{code}]  {k!r}  ({used[k]})')
        for k, v in bad: print(f'BROKEN [{code}]  {k!r} -> {v!r}  ({used[k]})')
        other_broken += len(bad)
    if args.unwrapped:
        for l in loose: print('UNWRAPPED ', l)
        print('unwrapped:', len(loose))
    return 1 if missing or broken or inline_broken or other_broken else 0


def cpp_literal(s):
    out = []
    for ch in s:
        if ch == '\\': out.append('\\\\')
        elif ch == '"': out.append('\\"')
        elif ch == '\n': out.append('\\n')
        elif ch == '\r': out.append('\\r')
        elif ch == '\t': out.append('\\t')
        elif ord(ch) < 32: out.append('\\x%02x' % ord(ch))
        else: out.append(ch)
    return '"' + ''.join(out) + '"'


def gen(args):
    dictionary = json.load(open(args.dict, encoding='utf-8'))
    other = siblings(args.dict)
    lit = lambda field, k: cpp_literal(other[field][k]) if other.get(field, {}).get(k) else 'nullptr'
    if other:
        rows = '\n'.join(f'    {{{cpp_literal(k)}, {cpp_literal(v)}, {lit("tw", k)}, {lit("ja", k)}}},' for k, v in dictionary.items() if v)
    else:
        rows = '\n'.join(f'    {{{cpp_literal(k)}, {cpp_literal(v)}}},' for k, v in dictionary.items() if v)
    stem = os.path.basename(args.dict)[:-len('.en.json')] if args.dict.endswith('.en.json') else ''
    names = ', '.join([os.path.basename(args.dict)] + [f'{stem}.{dict(OTHER)[f]}.json' for f in other])
    body = ('// Generated by common/NativeI18n/native_i18n.py from ' + names + '. Do not edit.\n'
            '#pragma once\n#include "NativeI18n.h"\n\n'
            f'inline constexpr nri::Entry {args.table}[] = {{\n{rows}\n    {{nullptr, nullptr}},\n}};\n')
    open(args.out, 'w', encoding='utf-8', newline='\n').write(body)
    print(f'{args.out}: {len(dictionary)} rows' + ''.join(f', {dict(OTHER)[f]} {sum(1 for k in dictionary if r.get(k))}' for f, r in other.items()))
    return 0


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')  # Chinese Windows consoles default to GBK
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('check'); c.add_argument('paths', nargs='+'); c.add_argument('--dict', required=True)
    c.add_argument('--missing-out'); c.add_argument('--unwrapped', action='store_true')
    g = sub.add_parser('gen'); g.add_argument('dict'); g.add_argument('out'); g.add_argument('--table', required=True)
    a = p.parse_args()
    sys.exit(check(a) if a.cmd == 'check' else gen(a))


if __name__ == '__main__':
    main()
