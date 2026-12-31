// ax_fast_rv.h - RISC-V (AX_RV_COPY, ax_rv_copy.h): the block decoders of the fast profile compiled a second time, with ld / sd in place of the calls to
// memcpy. ax_fast.h itself stays as it is, the pinned copy of aceapex-fast (scripts/axfast.lock): it is included again in a namespace, its memcpy redefined.
#pragma once
#include "ax_fast.h"
#include "ax_rv_copy.h"
#ifdef AX_RV_COPY
namespace axfrv {
#undef AX_FAST_H
#define memcpy(d, s, n) axrv::copy(d, s, n)
#include "ax_fast.h"
#undef memcpy
}
#endif
