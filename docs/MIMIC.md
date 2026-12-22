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

### Proportions

`p.proportions` holds MHR's 68 skeleton proportion parameters (`mimic::proportions()` lists name,
min and max; `mimic::proportion_index("uparms")` finds one). They scale bones, not the surface
shape: spine, neck, shoulder width, upper and lower arms, hands, hip width, upper and lower legs,
foot length and every finger segment per side (`l_index2_length`, `r_thumb1_offset`, ...). Values
are clamped to MHR's limits. Two conventions come straight from MHR:

- `uparms +1` lengthens the upper arm by about 10 cm, `neck_length +1` the neck by 10 cm, and
  `shoulder_width +1` widens each side by 8.4 cm.
- Finger `<finger>k_length` and `foot_length` are negative-is-longer: `l_index2_length +0.2`
  shortens the knuckle-1-to-2 bone by 2 mm, `foot_length +0.1` shortens the foot by 8.5 mm.

`l_hands`/`r_hands` scale the whole hand (and finger joints) about the wrist by \(2^s\), exactly as
MHR does, with a baked blend band at the wrist.

### Pinned measurements (MetaHuman-style)

Like MetaHuman's body constraints, `mimic::solve` takes measurements in centimetres and finds the
identity and proportions that hit them, staying as close as possible to the start body so the
measurements you did not pin follow naturally:

```cpp
const mimic::Constraint pins[] = {{mimic::Measure::Height, 182}, {mimic::Measure::Waist, 80},
                                  {mimic::Measure::ArmLength, 60}};
const mimic::SolveResult r = mimic::solve(pins);   // r.params, r.achieved, r.worst_error_cm
```

The 14 measures are `anatomy::Measurements::rows()` in order. The solver is a minimum-norm
Gauss-Newton on whitened variables (20 body and 5 hand identity components within ±3σ, plus 9
symmetric proportion groups), with a finite-difference Jacobian refined by Broyden updates and
backtracking. A pinned height is met exactly through `height_cm`. Four typical solves take about
2.5 s together (Release, 2 cores); the interactive path is still M2 work.

From the command line:

```sh
gamut body --model mimic --identity body00=1,head02=-1 --proportion uparms=0.3,r_hands=0.1 \
           --height 181 --expression smile --out hero.glb --measure -
gamut body --model mimic --list      # identity names, proportions with ranges, poses, expressions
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
committed asset has SHA-256 `202e7dff9b1740de9d3c45523b9b31ec0a29d1bdf559c1fa2533cffe687010e9`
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
   expression shapes as sparse 16-bit deltas (deltas under 2 µm dropped);
5. differentiates MHR's skinning for each of the 68 proportion parameters (central differences,
   h = 1e-3) into linear vertex and joint bases, except the hand scales, which are stored as
   wrist-subtree weights plus a blend-band residual and applied exactly (format version 2).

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
0.0004 mm at worst. Proportions at their limits and at random values, with and without identities,
reproduce MHR to 0.19 mm at worst (joints exact); the tolerance is 0.5 mm. Pose correctives are excluded on both sides because they are not baked.

### Parity fixture

`tests/anatomy/mimic_tests.cpp` ("the C++ generator matches the float64 bake reference") checks
seven vertices, four joints and the height of one identity (`identity[0] = 1.5`, `[3] = -1`,
`[20] = 2`, `[41] = 1`) against values computed by the bake in float64 before int16 quantisation,
to 0.02 mm. Regenerate them with `bake_mimic.py --assets DIR --fixture`; the identity and indices
are `FIXTURE_*` in the bake script. A second fixture ("proportions match the float64 bake
reference") covers six proportions, including a finger segment and a hand scale.

### Unit tests

`gamut_anatomy_tests` (14 MIMIC cases): topology and names; the default body passes
`anatomy::validate` with a closed surface, is floored and has its eyes in the sockets; parity
fixture; exact height scaling, with every joint inside the mesh for random ±2σ identities; identity
components move the regions they name; the ARKit shapes move the right side and region and keep the
surface closed; every starter pose skins to finite positions, nothing more than 6 cm below the
floor and the hands within 8 cm of the forearm height; the GLB carries 19,455 vertices, 43 morph targets, 60 joints and the
starter clips; proportions lengthen the bones they name, per finger and per side; extreme
proportions stay valid, closed and skinnable; tape measurements are plausible on the scan body;
pinned measurements solve within tolerance; and generation and expressions stay inside their time budgets (skipped under
sanitizers).

## Limits

- No separate eyeballs, teeth, gums, tongue or lashes yet: the eyes are the skin's sculpted eye caps
  and the mouth is a closed cavity (M3). The eye-look and tongue shapes are not in the ARKit list.
- `mouthClose` is approximated by MHR's lips-toward shape.
- No pose correctives, so deep bends lose volume (visible in a squat) (M6).
- LOD1 only (M7). The importer still builds LODs for exported GLBs.
- Semantic sliders with positive-is-longer units, sex/muscle/fat globals, presets, seeded Generate
  and `.gbody` storage are still M2. The solver is too slow for live dragging.
- Exported MIMIC GLBs have no skin textures, so the importer reports two material warnings, the same
  as mannequin bodies (M5).
- Selectable in `gamut body --model mimic`, not yet in the Character Creator (M8).
