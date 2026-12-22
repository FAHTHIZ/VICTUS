// SPDX-License-Identifier: Apache-2.0
// Deprecated forwarding header. The graph model and its compilers moved to the Luau-free
// `engine/graph` module (GAMUT::Graph, namespace gamut::graph) so the runtime can compile
// material graphs without linking the scripting VM. Include "gamut/graph/material_graph.hpp" and use
// gamut::graph:: instead; this header and the gamut::script names it re-exports will be removed
// after one release.
#pragma once
#include "gamut/graph/material_graph.hpp"

namespace gamut::script {
using namespace ::gamut::graph; // migration shim
} // namespace gamut::script
