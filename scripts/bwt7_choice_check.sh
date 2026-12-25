#!/bin/bash
# bwt7_choice_check.sh - the encoder's choice of a block method on a real tar (L22-KEEPV3-2; needs the network, not part of make test).
# src-perl: every file of perl-5.40.0.tar.gz (pinned SHA-256), sorted by path, packed USTAR mode 644 up to 128 MiB (xqbpb
# cld2enc1/step4/newtars4.py) = 98 775 040 bytes. Level 22 cuts it into 12 blocks; block 2 (8 493 056 bytes at 16 906 752) must stay
# CLD2 (method 2): without V3 its BWT reference frame shrank by 1.23 % and it left CLD2, decoding about 10x slower (L22-KEEPV3-1).
# Usage: scripts/bwt7_choice_check.sh [aceapex binary] [work dir]
set -euo pipefail
B=${1:-./aceapex}; W=${2:-$(mktemp -d)}; mkdir -p "$W"
URL=https://www.cpan.org/src/5.0/perl-5.40.0.tar.gz
SRC_SHA=c740348f357396327a9795d3e8323bafd0fe8a5c7835fc1cbaba0cc8dfe7161f
TAR_SHA=ae1ddc063fbe463d
[ -f "$W/perl.tar.gz" ] || curl -sSL --retry 3 -A curl/8.5.0 -o "$W/perl.tar.gz" "$URL"
[ "$(sha256sum < "$W/perl.tar.gz" | cut -c1-64)" = "$SRC_SHA" ] || { echo "bwt7_choice_src_perl	fail	source sha256"; exit 1; }
python3 -I - "$W" <<'EOF'
import sys, io, tarfile, subprocess
from pathlib import Path
W = Path(sys.argv[1]); root = W / 'x'; root.mkdir(exist_ok=True); CAP = 128 << 20
subprocess.run(['tar', '-xf', str(W / 'perl.tar.gz'), '-C', str(root)], check=True)
files = sorted((p for p in root.rglob('*') if p.is_file() and not p.is_symlink()), key=lambda p: str(p.relative_to(root)))
f = io.BytesIO(); total = 0
with tarfile.open(fileobj=f, mode='w', format=tarfile.USTAR_FORMAT) as t:
    for p in files:
        rel = str(p.relative_to(root)); b = p.read_bytes(); cost = 512 + (len(b) + 511) // 512 * 512
        if total + cost > CAP: continue
        total += cost; info = tarfile.TarInfo(rel[-99:]); info.mode = 0o644; info.size = len(b); t.addfile(info, io.BytesIO(b))
(W / 'src-perl.tar').write_bytes(f.getvalue())
EOF
[ "$(sha256sum < "$W/src-perl.tar" | cut -c1-16)" = "$TAR_SHA" ] || { echo "bwt7_choice_src_perl	fail	packed tar sha256"; exit 1; }
"$B" c --in "$W/src-perl.tar" --out "$W/src-perl.aet" --level 22 --threads 4 > /dev/null 2>&1
python3 -I - "$W/src-perl.aet" <<'EOF'
import sys, struct
a = open(sys.argv[1], 'rb').read()
assert a[:6] == b'ACEPX2' and struct.unpack_from('<I', a, 8)[0] == 7, 'not version 7'
nb = struct.unpack_from('<I', a, 24)[0]; base = 68 + 16 * (nb + 1)
bt = struct.unpack_from('<%dQ' % (nb + 1), a, 68); st = struct.unpack_from('<%dQ' % (nb + 1), a, 68 + 8 * (nb + 1))
b = 2; kind = a[base + bt[b]]
ok = nb == 12 and st[b] == 16906752 and st[b + 1] - st[b] == 8493056 and kind == 2
print('bwt7_choice_src_perl\t%s\tblock 2 of %d (%d B at %d): method %d (must be 2, CLD2)' % ('pass' if ok else 'fail', nb, st[b + 1] - st[b], st[b], kind))
sys.exit(0 if ok else 1)
EOF
