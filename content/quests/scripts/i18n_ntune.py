"""Add the three numbered tuning templates to a copy of the Abyss dictionary."""
import re, sys
from pathlib import Path
sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parent.parent
H = W / 'data/abyss_i18n.generated.h'
T = W / 'data/abyss_tables.py'
KEYS = ('等级N以后，升级时获得的潜在能力球中必定有紫色', '每换取N个潜在能力球，其中一个必定为金色', '倒地时，只失去33%的积攒，至多N个')
TAG = '# Numbered tuning templates'
LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
cpp = lambda s: '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def templ(s):
    s = s.replace('%', '%%')
    n = len(re.findall(r'(?<![A-Za-z])N(?![A-Za-z])', s))
    assert n == 1, (s, n)
    return re.sub(r'(?<![A-Za-z])N(?![A-Za-z])', '%s', s)


raw = H.read_bytes(); assert not raw.startswith(b'\xef\xbb\xbf')
text = raw.decode('utf-8'); crlf = '\r\n' in text; lines = text.replace('\r\n', '\n').split('\n')
rows = []
for k in KEYS:
    at = [i for i, l in enumerate(lines) if l.startswith('    {' + cpp(k) + ',')]
    assert len(at) == 1, (k, at)
    cols = LIT.findall(lines[at[0]]); assert len(cols) == 4, cols
    new = [templ(c) for c in cols]
    row = '    {' + ', '.join(cpp(c) for c in new) + '},'
    nxt = lines[at[0] + 1]
    if nxt.startswith('    {' + cpp(new[0]) + ','):
        assert nxt == row, nxt
    else:
        lines.insert(at[0] + 1, row)
    rows.append(new)
out = '\n'.join(lines)
if crlf: out = out.replace('\n', '\r\n')
H.write_bytes(out.encode('utf-8'))
for r in rows: print(' | '.join(r))

if not T.is_file(): sys.exit(0)
src = T.read_bytes().decode('utf-8'); assert chr(13) not in src
n = 1 + 2 * len(rows)
if TAG in src:
    L = src.split('\n'); i = L.index(TAG)
    assert all(l.startswith(('EXTRA[', 'FIX.setdefault(')) for l in L[i + 1:i + n])
    src = '\n'.join(L[:i] + L[i + n:])
blk = [TAG]
for zh, en, tw, ja in rows:
    blk.append(f'EXTRA[{zh!r}] = ({en!r}, {ja!r})')
    blk.append(f'FIX.setdefault({zh!r}, {{}})[\'zh-TW\'] = {tw!r}')
anchor = '# v65: zh-TW of the relic name / description like the catalog rows'
assert src.count(anchor) == 1
src = src.replace(anchor, '\n'.join(blk) + '\n' + anchor)
compile(src, str(T), 'exec')
T.write_bytes(src.encode('utf-8'))
print('central table: recorded', len(rows))
