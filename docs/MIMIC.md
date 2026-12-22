# MIMIC Human

MIMIC Human (ADR-0610) is Gamut's high-fidelity digital-human base model. It sits beside the
Gamut Anatomy mannequin generator (ADR-0600) and produces the same `anatomy::Body`, so skinning,
poses, measurements, validation, face expressions, GLB export and the starter clips work on it
unchanged. The plan, acceptance criteria and progress are in [MIMIC_ROADMAP.md](MIMIC_ROADMAP.md).

The name MIMIC is the owner's existing name for Gamut's digital-human work (see
[TECHNOLOGY_REGISTRY.md](TECHNOLOGY_REGISTRY.md)); no expansion has been established.

## What it is

| | |
|---|---|
| Source | Meta's Momentum Human Rig (MHR) v1.2.2, LOD1, Apache-2.0 ([upstream](https://github.com/facebookresearch/MHR), [paper](https://arxiv.org/html/2511.15586)); see [third_party/mhr/NOTICE](../third_party/mhr/NOTICE) |
| Surface | 18,439 positions (19,455 after UV seam splits), 36,874 triangles, one closed, manifold surface with a sculpted mouth cavity and eyelids |
| Identity | 45 components learned from scans: body 0-19, head 20-39, hands 40-44 (roughly unit variance; -3..3 covers the population) |
| Face | 72 FACS-style expression shapes; the 43 ARKit shapes Gamut uses are built from them |
| Skeleton | Gamut's 60-joint starter layout (Humanoid, fingers with three joints each, eyes, jaw, twist joints); MHR's 127-joint skin is remapped onto it |
| Rest pose | The starter A-pose. Elbow, knee and finger hinge axes match the starter clips, so every starter clip, controller, socket and ragdoll drives a MIMIC body |
| Joints | A regressor places each joint from the surface, so the skeleton follows identity changes (MHR's own skeleton does not) |
| Asset | `engine/anatomy/data/mimic_lod1.bin`, 5.7 MB, embedded in `gamut_anatomy` |

## Using it

```cpp
#include "gamut/anatomy/mimic.hpp"
namespace mimic = gamut::anatomy::mimic;

mimic::Params p;
p.identity[0] = 1.2f;    // body component 0
p.identity[20] = -0.8f;  // head component 0
p.height_cm = 178.0f;    // 0 keeps the identity's natural height
gamut::anatomy::Body body = mimic::generate(p);                 // about 1 ms
auto shapes = gamut::anatomy::expressions(body);                // 43 ARKit shapes, about 85 ms
gamut::anatomy::write_glb(body, "hero", clips_from, colour);    // same as mannequin bodies
```

`body.model` is `Model::Mimic` and `body.model_scale` records the height scale that was applied.
`mimic::facs(body)` returns the raw 72 FACS shapes and `mimic::arkit_recipe("jawOpen")` gives the
FACS mix behind one ARKit shape.

## Baking the asset

The runtime never reads MHR files; only the bake does. To rebuild the asset:

```sh
gh release download v1.2.2 -R facebookresearch/MHR -p "mhr-assets-v1-common.zip" -p "mhr-assets-v1-lod1.zip" -D mhr
(cd mhr && unzip -o mhr-assets-v1-common.zip && unzip -o mhr-assets-v1-lod1.zip)
python3 tools/anatomy/bake_mimic.py --assets mhr            # needs NumPy only
```

The bake checks both `.npz` inputs against pinned SHA-256 digests and is deterministic: the
committed asset has SHA-256 `de4aa879ca5b66bb3272206d2a89a94b48f2f245117f0ba897ca67e7718d5d0c`
and a rebuild must reproduce it byte for byte. `--report` prints joints and shape statistics.

The bake:

1. reposes MHR from its rest pose into the starter A-pose with linear blend skinning: the upper arm
   and forearm by bone direction and the clip elbow axis, the hand and fingers by the knuckle line
   (index base to pinky base) so the palm faces the thigh, the thumb by chained minimum rotations,
   the legs by the starter knee axis, the forearm twist joints blended from elbow to wrist;
2. remaps every MHR joint's skin weight onto its starter joint, keeps the 4 largest and quantises to
   8 bits;
3. fits each joint's regressor: minimum-norm affine weights over up to 192 vertices of the ring
   between the joint and its parent (eyes: vertices within 2.2 cm) that reproduce the rest joint
   exactly;
4. splits vertices at UV seams, converts centimetres to metres and stores the identity and
   expression shapes as sparse 16-bit deltas (deltas under 2 µm dropped).

## Verification

### Against Meta's own runtime

`tools/anatomy/verify_mimic_mhr.py` runs MHR's reference PyTorch code (`mhr._torch_rig`) on the
bake's repose transforms and compares it with the bake:

```sh
python3 -m venv /tmp/tv && /tmp/tv/bin/pip install numpy torch --index-url https://download.pytorch.org/whl/cpu
git clone https://github.com/facebookresearch/MHR mhr-src
/tmp/tv/bin/python tools/anatomy/verify_mimic_mhr.py --assets mhr --mhr-src mhr-src
```

Result on 2026-12-22 (MHR commit `eaa6b64d`, torch 2.16 CPU): the rest skeleton matches exactly
(rotation error 8e-16); the neutral body and 8 random identities within ±2.5σ reproduce to
0.0004 mm at worst. Pose correctives are excluded on both sides because they are not baked.

### Parity fixture

`tests/anatomy/mimic_tests.cpp` ("the C++ generator matches the float64 bake reference") checks
seven vertices, four joints and the height of one identity (`identity[0] = 1.5`, `[3] = -1`,
`[20] = 2`, `[41] = 1`) against values computed by the bake in float64 before int16 quantisation,
to 0.02 mm. Regenerate them with `bake_mimic.py --assets DIR --fixture`; the identity and indices
are `FIXTURE_*` in the bake script.

### Unit tests

`gamut_anatomy_tests` (9 MIMIC cases): topology and names; the default body passes
`anatomy::validate` with a closed surface, is floored and has its eyes in the sockets; parity
fixture; exact height scaling, with every joint inside the mesh for random ±2σ identities; identity
components move the regions they name; the ARKit shapes move the right side and region and keep the
surface closed; every starter pose skins to finite positions, nothing more than 6 cm below the
floor and the hands within 8 cm of the forearm height; the GLB carries 19,455 vertices, 43 morph targets, 60 joints and the
starter clips; and generation and expressions stay inside their time budgets (skipped under
sanitizers).

## Limits (M1)

- No separate eyeballs, teeth, gums, tongue or lashes yet: the eyes are the skin's sculpted eye caps
  and the mouth is a closed cavity (M3). The eye-look and tongue shapes are not in the ARKit list.
- `mouthClose` is approximated by MHR's lips-toward shape.
- No pose correctives, so deep bends lose volume (visible in a squat) (M6).
- LOD1 only (M7). The importer still builds LODs for exported GLBs.
- Raw identity components only; measurement sliders, presets and `.gbody` storage are M2.
- Not yet selectable in the Character Creator or `gamut body` (M8).
