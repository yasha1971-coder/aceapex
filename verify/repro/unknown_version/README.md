# A header version this build does not know (VERCHECK-1, 22.12.2026)

Claim `head_unknown_version` (scripts/cdec_test.sh): the empty archive and one non-empty archive of every version the library
writes (2 to 9), relabelled with 0, 1, 10, 11, 99, 0x102, 0x02000000, 0x80000002 and 0xFFFFFFFF, are refused by every entry point -
the C++ library (whole, checked, region, ranges, streams, stream), the C99 decoder (with its handle), the GPU library's plan, `aceapex d` / `r`,
`axdec`, the Python package - with the data error, before anything is allocated and before a byte is handed out.
Control: the library built with `-DAX_HDR_VERSION_NO_CHECK` (the reader of 2.6.5, which took any unknown version for 2) fails it.

- **99 is never assigned** (docs/FORMAT_ACEPX2.md 6): a test number that stays unknown. `verify/repro/spec_val/empty_v99.aet` uses it. A test on the
  next free number (it was 7) turns wrong the day the number is taken.
- **Non-empty archives matter:** an empty archive goes through its own check, a non-empty one through the dispatch of each entry.
- **When a version is added:** remove its number from the two lists (`UNK` in `unknown_version_test.cpp`, the tuple in `cli_test.py`) and put
  the next free one in; add an archive of it in scripts/cdec_test.sh.
- The stream decoder allocates one constant (576 B, its empty work queue) before it reads the header; the test allows up to 1 KiB there.
