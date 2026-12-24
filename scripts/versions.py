#!/usr/bin/env python3
"""versions.py - writes docs/VERSIONS.md, the version tree of ACEAPEX (VERSIONTREE-1, Yakiv 18.12).

Everything comes from git and the GitHub API, nothing from memory:
  - tags v*:            commit, date (git); GitHub Release, its files and their sha256 (API field `digest`);
  - DOI:                CITATION.cff of the ref given (identifiers "Software release vX" and the concept DOI);
  - what is new:        the first bullet of the version's section in CHANGELOG.md;
  - format and readers: the files present at each tag (src/ax_fast.h -> v3 fast, src/ax_cm.h -> v4 CM, src/ax_bwt.h ->
                        v5 BWT, src/ax_fastq.h -> v6 FASTQ, src/ax_cld2.h -> v7 BWT along tar records,
                        src/ax_fast8.h -> v8 fast level 26, src/ax_dense.h -> v9 DENSE, c/aceapex_decode.c -> C99, python/ -> Python, src/aceapex_gpu.h -> GPU library);
  - builds:             the job names of .github/workflows/ci.yml at the ref; the Release file names;
  - branches:           every branch of the repository against dev (ahead / behind, last commit).
A release without a DOI or without Release files is written as such, never filled in.
Usage: python3 scripts/versions.py [--ref origin/dev] [--out docs/VERSIONS.md] [--repo yasha1971-coder/aceapex] [--no-branches]
Needs git (with the tags fetched) and gh (read-only API)."""
import argparse, json, re, subprocess, sys

def sh(*a, ok=False):
    r = subprocess.run(a, capture_output=True, text=True)
    if r.returncode and not ok: raise RuntimeError(f"{' '.join(a)}: {r.stderr.strip()[:200]}")
    return r.stdout if not r.returncode else ""

def api(path):
    if "?" in path:   # a list: --paginate prints one array per page; one JSON value per line through --jq
        return [json.loads(x) for x in sh("gh", "api", "--paginate", path, "--jq", ".[] | @json").splitlines() if x.strip()]
    return json.loads(sh("gh", "api", path) or "null")

def show(ref, path):
    return sh("git", "show", f"{ref}:{path}", ok=True)

def vkey(t):
    m = re.match(r"v(\d+)\.(\d+)(?:\.(\d+))?(.*)", t)
    return (int(m[1]), int(m[2]), int(m[3] or 0), m[4]) if m else (0, 0, 0, t)

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ref", default="origin/dev"); ap.add_argument("--out", default="docs/VERSIONS.md")
    ap.add_argument("--repo", default="yasha1971-coder/aceapex"); ap.add_argument("--no-branches", action="store_true")
    a = ap.parse_args()
    alltags = sh("git", "tag", "--list").split()
    tags = sorted([t for t in alltags if re.fullmatch(r"v\d+\.\d+\.\d+(-[a-z]+)?", t)], key=vkey, reverse=True)   # software (ADR-013)
    papers = sorted([t for t in alltags if re.fullmatch(r"v\d+\.0|paper\d+-v\d+|v\d+\.\d+-[a-z-]+", t) and t not in tags], key=lambda t: sh("git", "log", "-1", "--format=%cs", t))
    rels = {r["tag_name"]: r for r in api(f"repos/{a.repo}/releases?per_page=100")}
    cff = show(a.ref, "CITATION.cff")
    dois = {m[2]: m[1] for m in re.finditer(r"value: (10\.\d+/zenodo\.\d+)\s+description: Software release (v[\d.]+)", cff)}
    concept = re.search(r"value: (10\.\d+/zenodo\.\d+)\s+description: Concept DOI", cff)
    chlog = show(a.ref, "CHANGELOG.md")
    def news(t):
        m = re.search(r"^## " + re.escape(t) + r"\b[^\n]*\n(.*?)(?=^## )", chlog, re.S | re.M)
        if not m: return "нет раздела в CHANGELOG"
        b = re.search(r"^- (.+?)(?:\n(?!  )|\Z)", m[1], re.S | re.M)
        txt = re.sub(r"\s+", " ", (b[1] if b else m[1].strip().split("\n")[0])).replace("|", "/")
        txt = re.sub(r"\*\*", "", txt); return txt[:170] + ("…" if len(txt) > 170 else "")
    out = ["# ACEAPEX — древо версий", "",
           f"Сгенерировано `scripts/versions.py` из git и GitHub API (ref `{a.ref}`); руками не править — перезапустить скрипт "
           "(шаг выпуска, RELEASE-команды).", "",
           f"Concept DOI (все версии): " + (f"[{concept[1]}](https://doi.org/{concept[1]})" if concept else "нет в CITATION.cff") + ".", "",
           "## 1. Выпуски", "",
           "| тег | дата | коммит | DOI версии | GitHub Release: файлы (sha256) | что нового (CHANGELOG) |", "|---|---|---|---|---|---|"]
    feats = {}
    for t in tags:
        c = sh("git", "rev-list", "-n", "1", t).strip(); d = sh("git", "log", "-1", "--format=%cs", t).strip()
        r = rels.get(t); doi = dois.get(t)
        files = "; ".join(f"`{x['name']}` {x.get('digest', 'sha256 ?').replace('sha256:', '')[:16]}…" for x in r["assets"]) if r and r["assets"] else ("Release без файлов" if r else "нет Release")
        rl = f"[{t}](https://github.com/{a.repo}/releases/tag/{t}): {files}" if r else files
        out.append(f"| {t} | {d} | `{c[:10]}` | " + (f"[{doi}](https://doi.org/{doi})" if doi else "нет в CITATION.cff") + f" | {rl} | {news(t)} |")
        tree = set(sh("git", "ls-tree", "-r", "--name-only", t).split())
        feats[t] = {"v3 fast": "src/ax_fast.h" in tree or "c/ax_fast.h" in tree, "v4 CM": "src/ax_cm.h" in tree, "v5 BWT": "src/ax_bwt.h" in tree,
                    "v6 FASTQ": "src/ax_fastq.h" in tree, "v7 BWT по tar": "src/ax_cld2.h" in tree, "v8 fast 26": "src/ax_fast8.h" in tree, "v9 DENSE": "src/ax_dense.h" in tree,
                    "C99": "c/aceapex_decode.c" in tree, "Python": any(p.startswith("python/") for p in tree),
                    "GPU-библиотека": "src/aceapex_gpu.h" in tree, "FPGA-хост": any("fpga" in p.lower() for p in tree)}
    out += ["", "### Теги статей и публикаций (ADR-013: `vN.0`, `paperN-v1` — заморожены, это не выпуски программы)", "",
            "| тег | дата | коммит | GitHub Release |", "|---|---|---|---|"]
    for t in papers:
        r = rels.get(t); out.append(f"| {t} | {sh('git', 'log', '-1', '--format=%cs', t).strip()} | `{sh('git', 'rev-list', '-n', '1', t).strip()[:10]}` | "
                                    + (f"[{t}](https://github.com/{a.repo}/releases/tag/{t})" if r else "нет Release") + " |")
    out += ["", "## 2. Профили формата и декодеры по выпускам", "",
            "По файлам в дереве тега (наличие кода, не замер). v2 (профиль по умолчанию) пишут и читают все выпуски. "
            "Кто какую версию заголовка читает — матрица FORMAT_ACEPX2 §6.1; уровни — LEVELMAP-1.", "",
            "| тег | " + " | ".join(next(iter(feats.values())).keys()) + " |", "|---|" + "---|" * len(next(iter(feats.values())))]
    for t in tags: out.append(f"| {t} | " + " | ".join("да" if v else "—" for v in feats[t].values()) + " |")
    out += ["", "## 3. Совместимость назад", "",
            "- dev читает архивы выпусков по фикстурам `verify/fixtures` (судья: `head_fixture_decode_*`, `head_cm_*`, `head_bwt_*`, "
            "conformance-набор `verify/fixtures/conf`): самые старые — фикстуры chr1 libzstd 1.4.8 / 1.5.5 (сентябрь 2026).",
            "- 2.9.3 читает новые архивы 2.10: суммы zstd-кадров, `--ra`, `--ra-gpu` — проверено (C++ verify и C99 axdec, "
            "отчёты ZCHKD-210, ARCH-GPU-1). Профиль FASTQ (версия 6) пишут и читают выпуски с 2.11.0.", "",
            "## 4. Архитектуры и сборки", "",
            "- Готовые бинарники — файлы GitHub Release (раздел 1). Всё остальное — из исходников.",
            "- Что проверяет CI (`.github/workflows/ci.yml` на ref):", ""]
    ci = show(a.ref, ".github/workflows/ci.yml")
    jobs = re.findall(r"^  ([A-Za-z0-9_-]+):\n(?:    name: (.+)\n)?", ci, re.M)
    for j, n in jobs: out.append(f"  - `{j}`" + (f": {n.strip()}" if n else ""))
    out += ["", "## 5. Ветки", "",
            "Замороженные эталоны вне этого репозитория: xqbpb `rafastq1` 5901b6b, `fpga1` f8651b7, `paper8` fc23682 - репозиторий "
            "xqbpb (TRINITY); опись веток - yasha-context `BUS/reports/TRINITY/TRINITY-FREEZE-1/BRANCHES.md`.", ""]
    if not a.no_branches:
        out += ["Каждая ветка aceapex против dev: впереди / позади на N коммитов, последний коммит. «влита» = впереди 0.", "",
                "| ветка | впереди / позади dev | последний коммит |", "|---|---|---|"]
        for b in sorted(x["name"] for x in api(f"repos/{a.repo}/branches?per_page=100")):
            try:
                cmp = api(f"repos/{a.repo}/compare/dev...{b}")
                last = cmp["commits"][-1]["commit"] if cmp["commits"] else api(f"repos/{a.repo}/commits/{b}")["commit"]
                st = "влита" if cmp["ahead_by"] == 0 else f"{cmp['ahead_by']} / {cmp['behind_by']}"
                out.append(f"| `{b}` | {st} | {last['committer']['date'][:10]} {last['message'].splitlines()[0][:110].replace('|', '/')} |")
            except Exception as e:
                out.append(f"| `{b}` | ? | не сравнить с dev: {str(e)[:60]} |")
    out += ["", "## 6. Как откатиться к выпуску", "", "```sh",
            "# 1) GitHub Release по тегу и сверка sha256 (vX.Y.Z = нужный тег)",
            "curl -LO https://github.com/yasha1971-coder/aceapex/releases/download/vX.Y.Z/aceapex-X.Y.Z-linux-x86_64.tar.gz",
            "curl -LO https://github.com/yasha1971-coder/aceapex/releases/download/vX.Y.Z/aceapex-X.Y.Z-linux-x86_64.tar.gz.sha256",
            "sha256sum -c aceapex-X.Y.Z-linux-x86_64.tar.gz.sha256",
            "# 2) исходники того же выпуска из Zenodo: страница DOI версии (раздел 1) -> архив исходников; или из git:",
            "git clone https://github.com/yasha1971-coder/aceapex && cd aceapex && git checkout vX.Y.Z && make",
            "```", "",
            "Проверено 18.12.2026 на v2.6.7: Release скачан, `sha256sum -c` OK, `aceapex d` распаковал фикстуру "
            "`verify/fixtures/chr1_4MiB.zstd-1.4.8.aet` в sha256 be1059b6… (= `verify/fixtures/chr1_4MiB.sha256`).", ""]
    open(a.out, "w").write("\n".join(out) + "\n")
    print(f"wrote {a.out}: {len(tags)} tags, {sum(1 for t in tags if t in rels)} releases, {sum(1 for t in tags if t in dois)} DOIs")

if __name__ == "__main__":
    sys.exit(main())
