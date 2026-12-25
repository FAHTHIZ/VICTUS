// SPDX-License-Identifier: Apache-2.0
// Links an embedded Gamut module and steps a physics world, so a broken subproject build fails
// to link or run.
#include "gamut/physics/physics.hpp"
#include "gamut/scene/scene.hpp"

#include <cstdio>

int main() {
    auto world = gamut::physics::PhysicsWorld::create();
    if (!world) {
        std::fprintf(stderr, "PhysicsWorld::create failed: %s\n", world.error().message.c_str());
        return 1;
    }
    gamut::scene::Scene scene;
    for (int i = 0; i < 10; ++i) (*world)->step(scene, 1.0f / 60.0f);
    std::printf("Gamut embedded as a subproject: 10 physics steps\n");
    return 0;
}
