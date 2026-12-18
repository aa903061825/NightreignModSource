from pathlib import Path
import argparse,hashlib,json
import pefile
p=argparse.ArgumentParser();p.add_argument('--exe',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
assert hashlib.sha256(a.exe.read_bytes()).hexdigest()=='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
pe=pefile.PE(str(a.exe),fast_load=True)
body=pe.get_data(0x70f8a7f,0x38)
with a.output.open('xb') as f:f.write(body)
print(json.dumps({'status':'PASS','rva':'0x70f8a7f','bytes':len(body),'sha256':hashlib.sha256(body).hexdigest()}))
