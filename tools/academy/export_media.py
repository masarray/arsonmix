"""Export bounded public media from CI without granting write access."""
import base64, hashlib, json, sys
from pathlib import Path

out=Path(sys.argv[1])
source=sys.argv[2]
for file in sorted(out.iterdir()):
    if not file.is_file() or file.suffix not in (".wav",".webm",".smix"):
        continue
    data=file.read_bytes()
    if not 100 < len(data) < 600000:
        raise SystemExit("unexpected media size: "+file.name)
    print("ACADEMY_MEDIA_META "+json.dumps(dict(name=file.name, size=len(data), sha256=hashlib.sha256(data).hexdigest(), source=source)), flush=True)
    encoded=base64.b64encode(data).decode()
    for i in range(0,len(encoded),2400):
        print("ACADEMY_MEDIA_DATA "+file.name+" "+encoded[i:i+2400],flush=True)
    print("ACADEMY_MEDIA_END "+file.name,flush=True)
