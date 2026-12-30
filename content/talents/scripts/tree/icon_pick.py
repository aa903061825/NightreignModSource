"""Resolve the generator's existence checks against the actual shipped atlas."""
import re
from pathlib import Path
BASE=Path(__file__).resolve().parents[2]/'../../native/Abyss/src'
ATLASES=['YY_ICONS']
cells=set(re.findall(r'\{"(\w+)", \d+, (?:true|false),', (BASE/'yongye_icons.h').read_text('utf8')))
names={'MENU_'+long+'Icon_'+s[1:]:s for s in cells for k,long in zip('IMPS',('Item','Menu','Property','Status')) if s.startswith(k)}
def atlas(a):
 assert a in ATLASES
 return names
def sprite(name):
 return names[name if name.startswith('MENU_') else 'MENU_'+name]

