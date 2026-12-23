# MakeHuman assets (CC0 1.0)

Source assets for the Gamut character pipeline (`tools/characters`, docs/CHARACTERS.md,
ADR-0179). Only MakeHuman **assets** are vendored; no MakeHuman program code (AGPL-3.0) is
included or used — the pipeline reads these files with its own Apache-2.0 loaders
(`tools/characters/mh.py`) and the C++ human generator (`engine/human`, ADR-0423).

- Upstream: https://github.com/makehumancommunity/makehuman
- Commit: `a8bc2d54ff0ac92e78ff71431b1023eda42bf482` (2024-06-26)
- Licence: CC0 1.0 Universal for the assets (upstream `LICENSE.md` section C: "The base mesh and
  proxies, Targets and modifiers, Textures, Clothes, Poses and expressions ... have been released
  under CC0 1.0 Universal"); full text in `LICENSE.ASSETS.md`, copied unmodified.
- Modifications: none to the content. Text files are gzip-compressed (`.gz`) to keep the
  repository small; `gzip -d` restores the upstream bytes.

| File here | Upstream path | Use |
|---|---|---|
| `base.obj.gz` | `makehuman/data/3dobjs/base.obj` | hm08 base mesh (body, helper eyelash strips, teeth and tongue groups); its forefoot is baked into the MIMIC toes by `tools/anatomy/bake_mimic_mh_feet.py` (ADR-0647) |
| `default.mhskel.gz` | `makehuman/data/rigs/default.mhskel` | 163-bone reference skeleton (joint positions from vertex groups) |
| `default_weights.mhw.gz` | `makehuman/data/rigs/default_weights.mhw` | reference skin weights, collapsed onto the Gamut 60-joint layout |
| `face-poseunits.bvh.gz`, `face-poseunits.json` | `makehuman/data/poseunits/` | facial pose units, baked into the 44 blend shapes |
| `high-poly.obj.gz`, `high-poly.mhclo.gz` | `makehuman/data/eyes/high-poly/` | eyeball proxy and its fitting data |
| `targets/*.target.gz` (1027 files) | `makehuman/data/targets/<group>/`, `macrodetails/height/`, `macrodetails/proportions/` | macro targets for every age (`universal-{male,female}-{baby,child,young,old}-{min,average,max}muscle-{min,average,max}weight`, `{african,asian,caucasian}-{male,female}-{baby,child,young,old}`), the height (`...-{min,max}height`), proportions (`...-{uncommon,ideal}proportions`) and breast (`female-...-{min,average,max}cup-{min,average,max}firmness`) macro targets (ADR-0428), and the detail targets of every modifier group except genitals |
| `faceunits/*.target.gz` (52 files), `faceunits/faceunits01.json` | the "Faceunits 01" asset pack, `https://files.makehumancommunity.org/functional/faceunits01.zip` (SHA-256 `d113107b...a80ce7146`, author Mika Suominen, every entry `"license": "CC0"` in the pack metadata kept here) | the 52 ARKit face shapes (`browDownLeft` ... `tongueOut`) as blend shapes on generated humans (ADR-0427) |
| `modeling_modifiers.json` | `makehuman/data/modifiers/modeling_modifiers.json` | modifier list (names, groups, target pairs) read by `engine/human` |

The targets, the modifier list and the face-unit pack are fetched by `python3 tools/characters/vendor_makehuman.py` (`--check` lists missing files); it writes byte-reproducible `gzip -9n` files.

To refresh: check out a newer upstream commit, copy the same paths, `gzip -9n` the text files,
update the commit above and in `docs/THIRD_PARTY_AND_LICENSES.md`, rebuild the characters and
review the renders.
