// SPDX-License-Identifier: Apache-2.0
// Stands in for a test suite whose modules or sources are not part of this build
// (GAMUT_MODULES, docs/MODULES.md). The test is registered but disabled.
#include <cstdio>
int main() {
    std::puts("skipped: this suite needs modules that are not in GAMUT_MODULES");
    return 0;
}
