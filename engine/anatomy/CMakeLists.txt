# SPDX-License-Identifier: Apache-2.0
# Gamut Anatomy: Gamut's own parametric human generator (ADR-0600). The template mesh
# (data/template.bin, baked by tools/anatomy/bake_template.py) is embedded at build time.
if(MSVC)
    set(_gamut_anatomy_embed hex)
else()
    set(_gamut_anatomy_embed incbin)
endif()
set(_gamut_anatomy_template ${CMAKE_CURRENT_SOURCE_DIR}/data/template.bin)
set(_gamut_anatomy_embedded ${CMAKE_CURRENT_BINARY_DIR}/generated/anatomy_template.cpp)
add_custom_command(OUTPUT ${_gamut_anatomy_embedded}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${_gamut_anatomy_template} -DOUTPUT=${_gamut_anatomy_embedded}
            -DSYMBOL=kAnatomyTemplate -DNAMESPACE=gamut::anatomy::embedded -DMODE=${_gamut_anatomy_embed}
            -P ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
    DEPENDS ${_gamut_anatomy_template} ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
    COMMENT "Embedding the anatomy template"
    VERBATIM)
set_source_files_properties(${_gamut_anatomy_embedded} PROPERTIES OBJECT_DEPENDS ${_gamut_anatomy_template})

gamut_add_module(anatomy
    SOURCES src/anatomy.cpp src/face.cpp src/glb.cpp src/measure.cpp src/pose.cpp ${_gamut_anatomy_embedded}
    DEPS GAMUT::Core)
