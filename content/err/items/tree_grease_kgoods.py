# add the 9 ERR greases to Core relic_sys::items::kGoods (tree line core/src), keeping it sorted.
import re
from pathlib import Path
import sys
p = Path(sys.argv[1])
s = p.read_bytes().decode('utf-8')
nl = '\r\n' if '\r\n' in s else '\n'
s2 = s.replace('1200, 1210, 1290, 1400,', '1200, 1210, 1290, 1380, 1390, 1400,', 1)
s2 = s2.replace('2000710, 2000740, 2001700,',
                '2000710, 2000740, 2001400, 2001410, 2001420, 2001430, 2001450, 2001480, 2001600, 2001700,', 1)
v = [int(x) for x in re.search(r'kGoods\[\] = \{([^}]*)\}', s2).group(1).replace(nl, ' ').split(',')]
assert v == sorted(v) and len(v) == len(set(v))
assert s2.count('2000740, 2001400, 2001410') == 1 and s2.count('1290, 1380, 1390, 1400') == 1
p.write_bytes(s2.encode('utf-8'))
print('kGoods', len(v), 'newline', repr(nl))
