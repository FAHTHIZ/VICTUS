/* SPDX-License-Identifier: Apache-2.0
 * Implementation unit for miniaudio (public domain / MIT-0, fetched by CMake) with stb_vorbis
 * (public domain / MIT, from miniaudio's extras) for Ogg Vorbis decoding. Built with third-party
 * warning settings; Gamut code only includes miniaudio.h. gamut_stb_vorbis.c is stb_vorbis v1.22
 * with Gamut's comment-header fixes, generated at configure time (cmake/GamutDependencies.cmake). */
#define STB_VORBIS_HEADER_ONLY
#include "gamut_stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "gamut_stb_vorbis.c"
