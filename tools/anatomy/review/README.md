# MIMIC visual review tools

Developer tools for reviewing MIMIC bodies by eye. CMake does not build them, and CI does not use them.

- `mimic_dump.cpp` writes bodies as small `.bin` files. Each argument is `NAME=SPEC`. SPEC is a
  `.gbody` path, `seed:N`, `preset:ID` or slider settings such as `frame=0.5,thigh_side=5`.
- `render.py` draws contact sheets from those files with a per-pixel depth buffer and smooth
  shading, welding UV-seam duplicates. Use this one: an earlier painter's-sort renderer drew false
  slivers at folds.

```sh
cmake --build build/rel --target gamut_anatomy
g++ -std=c++23 -O2 -Iengine/anatomy/include -Iengine/core/include tools/anatomy/review/mimic_dump.cpp \
    build/rel/engine/anatomy/libgamut_anatomy.a $(ls build/rel/engine/core/*.a) -o /tmp/mimic_dump
mkdir -p /tmp/rv && /tmp/mimic_dump /tmp/rv mean=seed:0 asym=upper_arm_side=4,thigh_side=5
python3 tools/anatomy/review/render.py '{"dir":"/tmp/rv","names":["mean","asym"],"out":"/tmp/rv/sheet.png","views":["front","back"]}'
```

Review each change against the mean body and the slider extremes, front, side and back, and zoom
into the joints a control touches (knee, ankle, groin, armpit, chest fold). Shading that also shows
on the unmodified mean body comes from the base mesh, not from the change being reviewed.
