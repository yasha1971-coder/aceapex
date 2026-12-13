// ax_bwt_embed.inc - the BWT block codec (src/bwt) and libsais in the library's own unit, for builds that compile
// src/aceapex_api.cpp alone (AX_BWT_EMBED, src/ax_bwt_cfg.h; TurboBench). Included once, at the end of aceapex_api.cpp.
// The files are the ones the separate build compiles, unchanged (verify/bwt/source.sha256): names that two of them define in the
// same anonymous namespace (each was its own unit) are renamed here for the length of one file.
#pragma once
#include "bwt/archive_h23.cpp"
#define Magic   ax_bwt_qf_Magic
#define Invalid ax_bwt_qf_Invalid
#define require ax_bwt_qf_require
#include "bwt/entropy_qf.cpp"
#undef Magic
#undef Invalid
#undef require
#include "bwt/entropy_v3.cpp"
#include "bwt/library_bwt.cpp"
#define Invalid ax_bwt_pp_Invalid
#define require ax_bwt_pp_require
#define put_var ax_bwt_pp_put_var
#define Reader  ax_bwt_pp_Reader
#include "bwt/preprocess.cpp"
#undef Invalid
#undef require
#undef put_var
#undef Reader
// libsais last: its macros (RESTRICT, prefetch helpers, ...) stay out of the files above; external names prefixed (ax_bwt_cfg.h)
#include "../third_party/libsais/src/libsais.c"
