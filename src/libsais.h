// libsais.h - points at the vendored header (third_party/libsais, Apache-2.0 WITH LLVM-exception). It lets a build whose only
// include path is src (TurboBench: -I<aceapex>/src) find <libsais.h> for the embedded codec (src/ax_bwt_cfg.h, AX_BWT_EMBED).
#include "../third_party/libsais/include/libsais.h"
