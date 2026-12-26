# Foundry

The showcase scene from the front page of the [README](../../README.md): the starter robot in a
sci-fi hangar. It shows physically based materials, reflections, volumetric fog lit by spot lights,
emissive surfaces with bloom and armour plates parented to an animated skeleton. Every mesh is an
engine primitive, so the sample needs no external art.

```bash
gamut run samples/showcase                    # play it (WASD to walk the robot)
gamut_editor samples/showcase                 # open it in Gamut Studio
gamut run samples/showcase --frames 60 --screenshot foundry.png
```

The scene is generated. To change it, edit `tools/generate_showcase.py` and run:

```bash
gamut new /tmp/showcase_template --template 3d
python3 samples/showcase/tools/generate_showcase.py /tmp/showcase_template samples/showcase
```
