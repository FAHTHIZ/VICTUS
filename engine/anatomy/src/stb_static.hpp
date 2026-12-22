// SPDX-License-Identifier: Apache-2.0
// File-local (static) stb_image_write for the anatomy module's GLB textures (ADR-0613); see
// engine/compute/src/stb_static.hpp. Treated as a system header.
#pragma once
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC system_header
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
