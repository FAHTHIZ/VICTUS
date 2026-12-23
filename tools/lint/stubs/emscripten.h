// SPDX-License-Identifier: Apache-2.0
// Lint-only stand-in for Emscripten's <emscripten.h>, so clang-tidy can analyse apps/web/main.cpp
// on hosts without the Emscripten SDK (tools/lint/run_clang_tidy.py adds this folder to the
// include path for that file only). Declares just what Gamut's Web entry point uses.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void emscripten_sleep(unsigned int ms);
#ifdef __cplusplus
}
#endif
#define EM_ASM(...) ((void)0)
