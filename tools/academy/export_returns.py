"""Convert actual native component captures to compact JPEG evidence."""
import base64, hashlib, json, subprocess, sys
from pathlib import Path
from PIL import Image
root=Path(sys.argv[1])
source=subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip()
for slug,w,h in (("reverb-sis-return",1120,430),("vocal-delay-return",1240,600)):
    with Image.open(root/(slug+".png")) as im:
        assert im.size==(w,h)
        im.convert("RGB").save(root/(slug+".jpg"),quality=88,optimize=True)
    data=(root/(slug+".jpg")).read_bytes()
    assert 12000<len(data)<350000
    print("ACADEMY_CAPTURE_META "+json.dumps(dict(slug=slug,width=w,height=h,sha256=hashlib.sha256(data).hexdigest(),bytes=len(data),sourceCommit=source,mode="actual native JUCE wet-only registry component snapshot")),flush=True)
    enc=base64.b64encode(data).decode()
    for i in range(0,len(enc),2400):
        print("ACADEMY_CAPTURE_DATA "+slug+" "+enc[i:i+2400],flush=True)
    print("ACADEMY_CAPTURE_END "+slug,flush=True)
