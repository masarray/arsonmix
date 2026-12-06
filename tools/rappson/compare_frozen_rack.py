# SPDX-License-Identifier: AGPL-3.0-only
import csv,sys
def read(p):
    rows=list(csv.DictReader(open(p,encoding="utf-8")))
    assert len(rows)==168,len(rows)
    return {(r["rate"],r["mode"],r["quality"],r["block"]):r for r in rows}
a,b=read(sys.argv[1]),read(sys.argv[2])
assert a.keys()==b.keys()
bad=[]
for k in a:
    for field in ("latency","pcm_hash","allocations"):
        if a[k][field]!=b[k][field]:bad.append((k,field,a[k][field],b[k][field]))
assert not bad,bad[:12]
print("RAPPSON_FROZEN_RACK_EXACT_PASS pairs=168")
