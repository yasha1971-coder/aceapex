#!/usr/bin/env python3
"""Checks the script embedded in .github/workflows/watch-judges.yml (CI job watch-judges-check).
1) it is extracted (text between the "python3 - <<'PY'" line and the closing "PY" line, 8-space indent removed) and
   compiled; 2) its TB-TABLE parser runs on the saved per-platform DMBs pages of TurboBench (WATCH-2, 29.11; until then
   three saved benchmark.md files), with no network:
   normal  (be36e1d, names "aceapex-fast"), renamed (1c02a50, the same numbers, names "aceapex\\_fast"),
   broken  (7f0ad5b, every codec name replaced by escaped underscores),
   broken2 (87f1f88, names overwritten by fragments: "zlib 1urbo 12", "memcpyx\\\\_fast 1", "aceapex\\\\_fast");
3) normal -> renamed gives no notice (name normalization), broken and broken2 raise (an item error: the item keeps
   its last value and sends no notice); a normal table with one name "lzav 1x_fast 8" raises (name form guard);
   norm() removes any number of backslashes.
Exit 1 on any failure."""
import ast, os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WF = os.path.join(ROOT, ".github/workflows/watch-judges.yml")
FX = os.path.join(ROOT, "research/watch/fixtures")

lines = open(WF).read().split("\n")
a = next(i for i, l in enumerate(lines) if l.strip() == "python3 - <<'PY'")
b = next(i for i in range(len(lines) - 1, a, -1) if lines[i].strip() == "PY")
src = "\n".join(l[8:] if l.startswith("        ") else l for l in lines[a + 1:b])
ast.parse(src)
print("1 embedded script: extracted and compiled,", len(src.splitlines()), "lines")

ns = {"__name__": "watch_check"}
exec(compile(src, "watch-judges.yml", "exec"), ns)
def load(name, edit=None):
    md = open(os.path.join(FX, name), encoding="utf-8").read()
    if edit: md = edit(md)
    ns["raw"] = lambda path: md
    return ns["item_tb"]()

fails = []
# WATCH-2 (29.11.2026): TB-TABLE reads turbobench_/bench_<platform>/benchmark_DMBs.md and turbobench_/micro_DMBs.md (the
# per-platform pages of scripts/bench_views.py; benchmark.md was removed in 50e48a0). Fixtures: the pages at TurboBench
# c8557770 (fixtures/dmbs-c8557770); the folder listing is faked from the file names. The benchmark-*.md fixtures of
# the single-file era stay for history.
DM = os.path.join(FX, "dmbs-c8557770")
def pages(edit=None, dirs=None):
    files = {f: open(os.path.join(DM, f), encoding="utf-8").read() for f in os.listdir(DM)}
    if edit: files = {f: edit(f, md) for f, md in files.items()}
    names = dirs if dirs is not None else sorted(f[:-3] for f in files if f.startswith("bench_"))
    ns["gh"] = lambda path, *a: [{"type": "dir", "name": n} for n in names] + [{"type": "file", "name": "micro_DMBs.md"}]
    def raw(path):
        rel = path.split("contents/turbobench_/", 1)[1].split("?", 1)[0]
        key = "micro_DMBs.md" if rel == "micro_DMBs.md" else rel.split("/", 1)[0] + ".md"
        if key not in files: raise RuntimeError(f"raw {path}: not found")
        return files[key]
    ns["raw"] = raw
    return ns["item_tb"]()

normal = pages()
want = {"linux-aarch64 #1", "linux-riscv64 #1", "linux-x86_64 #1", "macos-aarch64 #1", "windows-x86_64 #1"}
names = {r["name"] for t in normal.values() for r in t["aceapex"]}
mem = {k: t["memcpy"]["D"] for k, t in normal.items()}
if set(normal) != want or names != {"aceapex_fast 1"} or not all(mem.values()):
    fails.append(f"normal: tables {sorted(normal)}, names {sorted(names)}, memcpy {mem}")
print(f"2 per-platform DMBs pages: {len(normal)} tables with aceapex rows {sorted(normal)}, names {sorted(names)}, memcpy D in every table")

ref = {f"{k}|{r['name']}": r["D"] for k, t in normal.items() for r in t["aceapex"]}
notes = ns["tb_notices"](normal, pages(), ref)
if notes: fails.append(f"the same pages twice: unexpected notice {notes}")
renamed = pages(lambda f, md: md.replace("aceapex\\\\_fast", "aceapex-fast"))
notes = ns["tb_notices"](normal, renamed, ref)
if notes: fails.append(f"aceapex\\_fast -> aceapex-fast: unexpected notice {notes}")
print(f"3 the same pages twice, and with aceapex-fast names: notices {notes or 'none'}")

for n, (label, kw) in enumerate([
        ("broken markup: every codec name replaced by escaped underscores", dict(edit=lambda f, md: re.sub(r"(\|)([a-z][a-z0-9_\\-]*)( [0-9]+\|)", r"\1\\_\\_\3", md))),
        ("another view: D MB/s not the sorted column", dict(edit=lambda f, md: md.replace("**D MB/s**", "[D MB/s](benchmark_DMBs.md)"))),
        ("a column renamed: Name -> Codec", dict(edit=lambda f, md: md.replace("[Name](", "[Codec]("))),
        ("layout changed: no bench_<platform> folder", dict(dirs=[])),
        ("negative control: one name 'lzav 1x_fast 8'", dict(edit=lambda f, md: md.replace("|lzav 1|", "|lzav 1x_fast 8|", 1)))], 4):
    try:
        pages(**kw); fails.append(f"{label}: no error raised")
    except RuntimeError as e:
        print(f"{n} {label}: RuntimeError ({str(e)[:110]})")

got = [ns["norm"](x) for x in ("aceapex-fast 1", "aceapex\\_fast 1", "aceapex\\\\_fast 1", "aceapex\\\\\\_fast 1")]
if set(got) != {"aceapex_fast 1"}: fails.append(f"norm: {got}")
print(f"7 norm with 0-3 backslashes: {sorted(set(got))}")

# EXT with no network: GitHub search per keyword, HN (hn.algolia.com) with the same author filter
GH_ITEMS, HN_HITS = {}, {}
def fake_gh(*a):
    if a[0] == "graphql": return {"data": {"repository": {"discussions": {"nodes": []}}}}
    if "search/issues" in a:
        q = next(x for x in a if x.startswith("q=")); kw = q.split('"')[1]; pr = q.endswith("is:pr")
        return {"items": [it for it in GH_ITEMS.values() if kw in it["_kw"] and ("pull_request" in it) == pr]}
    return []
def issue(n, login, kws): return {"html_url": f"https://github.com/x/y/issues/{n}", "title": f"t{n}", "updated_at": "2026-11-09T00:00:00Z",
                                  "user": {"login": login, "type": "User"}, "_kw": kws}
def hit(oid, author, text, tag="comment"): return {"objectID": oid, "author": author, "comment_text": text, "created_at": "2026-11-09T00:00:00Z", "_tags": [tag]}
ns["gh"], ns["hn"] = fake_gh, (lambda q: [h for h in HN_HITS.values() if q in h["comment_text"].lower()] + [hit("fz", "carol", "pan ram fuzzy")])
GH_ITEMS = {1: issue(1, "alice", {"aceapex"}), 3: issue(3, "erin", {"panvram"})}; HN_HITS = {"h1": hit("h1", "dave", "old aceapex thread")}
old_state = {"seen": {GH_ITEMS[1]["html_url"]: GH_ITEMS[1]["updated_at"]}, "discussions": {}}   # state before this change
st, n0 = ns["item_ext"](old_state)
GH_ITEMS.update({2: {**issue(2, "alice", {"aceapex"}), "pull_request": {}}, 5: issue(5, "erin", {"panvram"}), 4: issue(4, "yasha1971-coder", {"aceapex"})})
HN_HITS.update({"h2": hit("h2", "bob", "panvram looks fast", "story"), "h3": hit("h3", "EMPTYCONTOUR", "aceapex 2.6.1 is out")})
st2, n1 = ns["item_ext"](st)
want_in = ["issues/2: new, author alice", "issues/5: new, author erin", "item?id=h2: HN post, author bob"]
want_out = ["issues/3", "issues/4", "id=h1", "id=h3", "id=fz"]
txt = " ".join(n1)
if n0: fails.append(f"EXT: first run after the change notified {n0}")
if not all(w in txt for w in want_in) or any(w in txt for w in want_out):
    fails.append(f"EXT: second run notices {n1}")
if set(st.get("hn", {})) != {"h1"} or st.get("keywords") != ns["KEYWORDS"]: fails.append(f"EXT: baseline state {st.get('hn')} {st.get('keywords')}")
print(f"8 EXT: baseline after the change {len(n0)} notices (HN {sorted(st['hn'])}); next run: {txt or 'none'}")

if fails:
    print("FAIL:\n- " + "\n- ".join(fails)); sys.exit(1)
print("watch-judges check: pass")
