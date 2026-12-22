/* dolphin/dvd.h for files that also use the C library: include this after the system headers.
   The SDK's types.h declares its own size_t, wchar_t and wint_t; keep them out of the way. */
#pragma once
#define size_t sdk_size_t
#define wchar_t sdk_wchar_t
#define wint_t sdk_wint_t
#include "dolphin/dvd.h"
#undef size_t
#undef wchar_t
#undef wint_t
