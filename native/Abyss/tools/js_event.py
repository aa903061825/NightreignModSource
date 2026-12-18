"""Print events from a DarkScript3 .js decompile: js_event.py <file.js> <event id>...
(reference only - the Ultra pack ships .js decompiles next to its EMEVDs)."""
import re
import sys

text = open(sys.argv[1], encoding="utf-8", errors="replace").read()
for eid in sys.argv[2:]:
    m = re.search(r"^\$Event\(" + eid + r",.*?^\}\);", text, re.S | re.M)
    print(m.group(0) if m else f"event {eid}: not found")
    print()
