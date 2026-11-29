[written by ChatGPT (AI) at the author's request; checked by the author]

# H2.3 pre-BWT transforms: frozen source

The dictionary and E8/E9 transforms are adapted from our MIT-licensed
[xqbpb/fast/evolve_fast.cpp](https://github.com/yasha1971-coder/xqbpb/blob/95c51e9915b988eb472aa362c191e7abd2c88349/fast/evolve_fast.cpp),
commit `95c51e9915b988eb472aa362c191e7abd2c88349` (core0 rev14 defaults).
Original source: 27,639 B, SHA256
`da8aa59896dac0c41f76e6069a7dafbf798e8a1c45042889d86a7f45f2cd5ad6`,
Git blob `0b1edf3520516cd3d52c331d5cb126b9664a0174`.

The unchanged MIT notice is retained as `LICENSE_XQBPB`: 1,072 B, SHA256
`023ef21a122027aa6152ffb0cad6163090f0e4b095b647ef7c3e0da91a00a0aa`.
Copyright 2026 yasha1971-coder. Only the transforms are adapted here; none of
the evolve-fast context mixer, arithmetic coder or timing harness is imported.

Pinned sections: E8/E9 lines167--178; absent-byte dictionary183--269;
escape dictionary289--344. The original defaults are DX_SCHEME=3,
DX_DMAX=8192 (effective mixed-code capacity8160), DX_THR=16 and DX_HYB=1.
The optional `DICT_FIXED` list is not used. Adaptive dictionaries are serialized
in-band, with all header and dictionary bytes charged before BWT.

The three exclusive candidates are plain, E8/E9 and hybrid dictionary, as in
the original selector. E8/E9 uses the opcode's block-local position, a signed
25-bit wrap, and a five-byte scan skip after either opcode, even when the value
is outside the eligible range. It preserves length and uses the same forward
scan in the inverse with subtraction.

Dictionary words are maximal ASCII-letter runs, preserving case, length2--32.
When at least two byte values are absent, their ascending set supplies one-byte
and two-byte codes. Words are ranked by occurrence count times bytes saved;
ties use the word bytes. Otherwise the least frequent byte (lowest on ties)
escapes literals and mixed one/two-byte word indices; count threshold16,
maximum8160 words. The absent-byte scheme retains its original count threshold4.

Our adapter adds one charged byte before each dictionary payload to distinguish
absent-byte(0) from escape(1), replacing the old container's `esc_kind` flag.
After that byte, generated dictionary payloads retain the original grammar.
Plain and E8/E9 have no extra inner payload header; their outer filter ID and
lengths must be charged by the H23 container. The encoder selects the smallest
complete archive, not the shortest transformed input. This module does no choice.

Decoder changes are bounds checks, canonical ULEB validation, bounded ASCII
dictionary words/capacities, duplicate/undefined-code rejection, and exact
expected-output/complete-input checks. They replace the original unchecked
pointer varint and newline parsing. Both sides reject vector aliasing and
inputs/outputs >=16MiB. A non-applicable dictionary returns false with an empty
error; malformed data or format/allocation errors return a nonempty error.

Saved source anchors are not new H23 measurements. At the same pinned commit,
`cloud/probe1/results.log` v055 reports dictionary stream sizes4,789,758 B for
text_en,6,034,304 B for text_src and2,268,648 B for XML. These modes were selected
by evolve-fast's own entropy coder, not by the H23 BWT pipeline. They cannot
establish H23 density or speed. The pinned `dev2/LOCK.md` and checksum file
match the hashes recorded in CROWN-2 LOCK.json.
