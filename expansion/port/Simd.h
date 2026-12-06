// GPL-2.0-or-later. SSE2 semantics on Intel and ARM64.
#pragma once
#if defined(__aarch64__) || defined(_M_ARM64)
#include <sse2neon.h>
#else
#include <emmintrin.h>
#include <xmmintrin.h>
#endif
