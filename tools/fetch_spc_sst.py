# Pinned to a commit of the SingleStepTests repository (see tools/fetch_sst.py): upstream changes cannot silently alter the tests.
#!/usr/bin/env python3
"""Fetch a sample of SingleStepTests/spc700 vectors and convert them to a simple text format."""
import json, sys, urllib.request, os, concurrent.futures as cf
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
def work(i):
    n = f"{i:02x}"
    dst = os.path.join(out, n + ".txt")
    if os.path.exists(dst): return n, 0
    req = urllib.request.Request(f"https://raw.githubusercontent.com/SingleStepTests/spc700/67d15f492b2740964abd4efd1229e0ec9c342228/v1/{n}.json", headers={"Range": "bytes=0-250000"})
    try: data = urllib.request.urlopen(req, timeout=60).read().decode()
    except Exception: return n, -1
    cut = data.rfind('},{"name"')
    if cut < 0: return n, -1
    arr = json.loads(data[:cut + 1] + "]")
    L = []
    for t in arr:
        i_, f = t["initial"], t["final"]
        regs = lambda r: " ".join(str(r[k]) for k in ("pc", "a", "x", "y", "sp", "psw"))
        L.append("T " + t["name"].replace(" ", "_"))
        L.append("I " + regs(i_)); L.append("R " + " ".join(f"{a} {v}" for a, v in i_["ram"]))
        L.append("F " + regs(f)); L.append("R " + " ".join(f"{a} {v}" for a, v in f["ram"]))
        L.append("C %d" % len(t["cycles"]))
    open(dst, "w").write("\n".join(L) + "\n")
    return n, len(arr)
bad = 0
with cf.ThreadPoolExecutor(16) as ex:
    for n, k in ex.map(work, range(256)):
        if k < 0: bad += 1; print("fail", n)
print("done, failures:", bad)
