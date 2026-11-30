# verify/cm — CM-1 reference data (docs/CM-1.md 2a, 7)

- `ref_rev26.sha256` — the snapshot's stand-alone reference archives of the 13 pieces (DEV-2 7 + HOLD-2 6) and its source,
  as delivered by TRINITY (LAB/CM1/model_v1_ref). The archives are not in git (19.2 MB); a snapshot swap replaces this
  list together with `src/ax_cm_model.h`.
- `pieces.sha256` — the 13 pieces, restored by the snapshot's own decoder built from the tagged source (`g++ -O2 -w`); equal
  to the DEV-2 lock (xqbpb dev2/LOCK.md) and the HOLD-2 list (xqbpb hold2/blocks_sha256.txt).
- `g1_cross.cpp` — gate G1 at the contract level: (a) reference archive -> aceapex block -> decode = piece; (b) aceapex
  encode -> stand-alone archive = reference archive, byte for byte. Negative control `G1_CONTROL=1`.
