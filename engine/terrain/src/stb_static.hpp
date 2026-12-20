// SPDX-License-Identifier: Apache-2.0
// Private, file-local copies of stb_image (decode) and stb_image_write's zlib compressor for
// heightmap import and export. Everything is `static`, so these do not clash with the engine's
// shared stb implementation in victus_render. Treated as a system header: third-party warnings
// are not ours to fix.
#pragma once
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC system_header
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
