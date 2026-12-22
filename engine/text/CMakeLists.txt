# SPDX-License-Identifier: Apache-2.0
# Text shaping (HarfBuzz), bidirectional layout (SheenBidi) and glyph rasterisation (ADR-0224).
gamut_add_module(text
    SOURCES src/text.cpp src/system_fonts.cpp
    DEPS GAMUT::Core
    PRIVATE_DEPS gamut_harfbuzz gamut_sheenbidi)
target_include_directories(gamut_text SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
