#!/usr/bin/env python3
"""gen.py - the regression input of head_fastq_cli (2.11 candidate gate, REL211-1): 160 FASTQ records of 100-159 bases,
deterministic (LCG seed 20261219), about 50 KB. reads.aet is this file through `aceapex c --profile fastq` (header version 6).
Usage: python3 gen.py > reads.fq"""
import sys
s = 20261219
def rnd():
    global s
    s = (s * 6364136223846793005 + 1442695040888963407) & (2**64 - 1)
    return s >> 33
out = []
for i in range(160):
    L = 100 + rnd() % 60
    out.append("@SRR%u.%u length=%u\n" % (rnd() % 1000, i, L))
    out.append("".join("ACGTN"[rnd() % (5 if j % 97 == 0 else 4)] for j in range(L)) + "\n+\n")
    out.append("".join(chr(35 + rnd() % 40) for _ in range(L)) + "\n")
sys.stdout.write("".join(out))
