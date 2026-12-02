# The vectors are pinned to a commit of the SingleStepTests repository, so a change upstream cannot silently change what the
# conformance tests check. To update: look up the new commit, change the hash below, delete build/emu/sst and rerun the test.
import json, sys, urllib.request, os, concurrent.futures as cf
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
names = [f"{i:02x}.{m}" for i in range(256) for m in "en"]
def work(n):
    dst = os.path.join(out, n + ".txt")
    if os.path.exists(dst): return n, 0
    req = urllib.request.Request(f"https://raw.githubusercontent.com/SingleStepTests/65816/307c63f5673c8c6b861c52f71ddb89212a227480/v1/{n}.json", headers={"Range": "bytes=0-300000"})
    try:
        data = urllib.request.urlopen(req, timeout=60).read().decode()
    except Exception as e:
        return n, -1
    # keep complete test objects only: cut at last '}, {"name"'
    cut = data.rfind('},\n{ "name"')
    if cut < 0: return n, -1
    arr = json.loads(data[:cut + 1] + "]")
    L = []
    for t in arr:
        i, f = t["initial"], t["final"]
        def regs(r): return " ".join(str(r[k]) for k in ("pc","s","p","a","x","y","dbr","d","pbr","e"))
        L.append("T " + t["name"].replace(" ", "_"))
        L.append("I " + regs(i)); L.append("R " + " ".join(f"{a} {v}" for a, v in i["ram"]))
        L.append("F " + regs(f)); L.append("R " + " ".join(f"{a} {v}" for a, v in f["ram"]))
    open(dst, "w").write("\n".join(L) + "\n")
    return n, len(arr)
bad = 0
with cf.ThreadPoolExecutor(16) as ex:
    for n, k in ex.map(work, names):
        if k < 0: bad += 1; print("fail", n)
print("done, failures:", bad)
