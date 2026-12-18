# Naming

This page asks whether VICTUS is a good name for the engine. To answer, it looks at how about 220 other game engines are named, scores VICTUS on memorability, pronounceability, searchability and collisions, checks 14 alternatives and makes a recommendation. The decision is recorded as ADR-0340 in [Technology decisions](TECHNOLOGY_DECISIONS.md). Nothing in the code has been renamed.

This is a naming study, not legal advice. The trademark records below come from public registers and trademark-search sites as of December 2026. Before any commercial launch, paid service, store listing under the name, or trademark filing, have a trademark lawyer run a clearance search.

## Recommendation

Keep VICTUS, and write "VICTUS Engine" wherever the name stands alone (repository description, website title, store pages, package names, social handles). Do not rename now.

- The name is strong on sound and memory: two syllables, said one way, with a Latin root that reads as "victory".
- Its weak point is search and the HP collision: "Victus" is a registered HP mark for gaming computers, and HP's Victus laptops fill search results. Adding "Engine" fixes most of the search problem. The trademark overlap is next to the engine's market (gaming hardware, not software) and matters most if VICTUS ever sells something under the name.
- None of the 14 alternatives is clearly better. Most short V-names are already used in software or games, and the ones that are fairly free are weaker names.
- A rename would touch every namespace (`victus::`), the CLI (`victus`), file formats, the website, documentation and the brand. If the owner wants a different name, do it before 1.0 and the first public release, pick a coined V-name so the mark and Vix still work, and get a lawyer's clearance search first. Vixel is the best-fitting candidate, though it is not free of collisions.

## How game engines are named

The sources were the [Wikipedia list of game engines](https://en.wikipedia.org/wiki/List_of_game_engines) (about 170 entries, read through the [MediaWiki API](https://en.wikipedia.org/w/api.php?action=parse&page=List_of_game_engines&prop=wikitext&format=json)) and the GitHub topics [game-engine](https://github.com/topics/game-engine) and [3d-game-engine](https://github.com/topics/3d-game-engine), for open-source engines that Wikipedia does not list. Names that appear in both are counted once. Each engine is listed under its main pattern; a few could go under two.

| Pattern | Engines | Count |
|---|---|---|
| A real word with a feeling or image | Unity, Unreal Engine, Source, Source 2, Frostbite, Snowdrop, Anvil, Decima, Jade, Messiah, Vision, Essence Engine, Creation Engine, Construct, Stride, Torque3D, Chrome Engine, Crystal Space, Crystal Tools, Luminous Engine, Northlight, Dunia Engine, Enforce, Kinetica, Freescape, Iron Engine, Gold Box, Infinity Engine, Odyssey Engine, Aurora toolset, Electron toolset, Serious Engine, Vengeance Engine, Zero, Fusion (Clickteam), Starling Framework, Phaser, Marmalade, Codea, Twine, Scratch, Roblox, Solar2D, Bevy, Kivy, Excalibur.js, Amethyst, Armory, Spartan, Hazel, Overload, Ambient, Sokol, Filament | 54 |
| A coined, borrowed or blended word | Godot, Defold, Irrlicht, Gamebryo, Unigine, Leadwerks, Pyrogenesis, Wintermute Engine, Urho3D, Fyrox, Flax Engine, Lumix Engine, Esenthel, NeoAxis, Evergine, Ebitengine, Macroquad, Heaps, Kha, Kore, Raylib, Ursina, Pyxel, Nazara, Banshee, Oxygine, Polycode, ShiVa, Xenko, Harfang 3D, Cerberus X, BlitzMax, Clausewitz, Divinity Engine, Dagor Engine, Genie Engine, LithTech, Virtools, Moai SDK, Stencyl, Stratagus, StepMania, Exult, Flixel, HaxeFlixel, Magnum | 46 |
| Plain description: "game", "maker", "studio", "editor" | GameMaker, RPG Maker, Pixel Game Maker MV, Adventure Game Studio, Adventure Game Interpreter, Game Editor, GameSalad, Gamestudio, GDevelop, AppGameKit, Buildbox, DX Studio, CraftStudio, World Builder, Zillions of Games, Future Pinball, Visual Pinball, GB Studio, PuzzleScript, Bitsy, Ren'Py, Pygame, MonoGame, Cocos Creator | 24 |
| A studio or company name plus "Tech" or "Engine" | id Tech 2 to 8, CryEngine, REDengine, 4A Engine, IW engine, Rockstar Advanced Game Engine (RAGE), MT Framework, Fox Engine, Amazon Lumberyard, Autodesk Stingray, Vicarious Visions Alchemy, UbiArt Framework, HeroEngine, HPL Engine, Shark 3D, PhyreEngine, ForgeLight, VRAGE, Silent Storm engine, Panta Rhei, LyN, Q | 22 |
| An acronym, or letters and numbers | O3DE, OGRE, SAGE, SCUMM, iMUSE, M.U.G.E.N, EGO, ORX, TOSHI, OHRRPGCE, TIC-80, PICO-8, C4 Engine, A-Frame, Dim3, Delta3D, XnGine, Qfusion, ioquake3, Jake2, FNA, bgfx, LÖVE (and LÖVR) | 23 |
| A technology suffix: ".js", "3D", "GDX", "2d", "Py" | Three.js, Babylon.js, PlayCanvas, Blend4Web, Panda3D, Horde3D, Ardor3D, Flare3D, Visual3D Game Engine, Java 3D, jMonkeyEngine, LibGDX, PlayN, Cocos2d, LayaAir, Turbulenz, Melon.js, Kaboom.js, PixiJS, Monkey X, Torque 2D, Wicked Engine, CopperCube, Castle Game Engine | 24 |
| Named after the game it was built for | Wolfenstein 3D engine, Doom engine, Quake engine, GoldSrc, Build engine, Dark Engine, Cube Engine, Cube 2 Engine, Jedi, Aleph One, FreeSpace 2 Source Code Project, OpenMW, OpenClonk, OpenRA, Spring, Blender Game Engine, OpenSimulator, WorldForge, DimensioneX, Enigma Engine, Xash3D, Pie in the Sky, NScripter | 23 |
| Total | | 216 |

What the list shows:

- The best-known engines have short, real or real-sounding words with a feeling behind them: Unity (togetherness), Unreal (beyond reality), Godot (a play), Source, Frostbite, Decima. They are two or three syllables and say nothing about technology.
- Descriptive names (GameMaker, RPG Maker, GDevelop) are easy to understand and almost impossible to protect or to find in search.
- Technology suffixes (".js", "3D", "GDX") age badly and tie the name to one language or era.
- Company-plus-engine names (id Tech, CryEngine, REDengine) work only when the company is already famous.
- Coined words (Godot, Defold, Fyrox, Flax) are the easiest to search and to protect, as long as they are easy to say.
- Latin and classical names are rare among engines (Decima is one), so VICTUS stands out in its category.

## VICTUS, scored

| Criterion | Score (1 to 5) | Notes |
|---|---|---|
| Memorability | 4 | Six letters, two syllables, a hard V-K-T sound. It calls up "victory" and "Invictus", which helps people remember it. |
| Pronounceability | 4 | English speakers say "VIK-tus" without hesitation, and most European languages say it the same way. Classical Latin says "WEEK-toos" ([Wiktionary](https://en.wiktionary.org/wiki/victus)), which almost no one will use. The only spelling mistake people are likely to make is "Victis". |
| Meaning | 3 | In Latin, *victus* means "way of life, nourishment, that which sustains life". It is also the past participle of *vincere*, so it can mean "conquered" ([Wiktionary](https://en.wiktionary.org/wiki/victus)). Most readers will take it as "victory"; the few who know Latin may read "defeated". |
| Fit with the identity | 5 | The V is the whole identity: the mark is a V of steps and a slab, and Vix's fins are that V. Another V-name would keep all of it; a name with a different first letter would mean a new mark. |
| Searchability | 2 | Searching "Victus" finds HP laptops: HP sells a whole [Victus by HP](https://www.hp.com/us-en/shop/vwa/laptops/brand=Victus-by-HP) range. On GitHub the [most-starred repositories matching "victus"](https://github.com/search?q=victus&type=repositories&s=stars&o=desc) are fan and lighting tools for HP Omen and Victus laptops. "VICTUS engine" or "VICTUS game engine" finds the project. |
| Collisions | 2 | See below: a registered HP mark for gaming computers, a pending software mark, and other software and games called Victus. |

## Who else is called Victus

Trademarks:

- HP: VICTUS, US registration 8060911 (serial 90240149), registered 9 December 2025 in class 9 for "gaming computers; gaming laptop computers; gaming notebook computers" ([Furm record](https://furm.com/trademarks/victus-90240149)). HP narrowed the goods to gaming computers during an opposition by Corning ([TTAB filing](https://ttabvue.uspto.gov/ttabvue/ttabvue-91269373-OPP-16.pdf)). In Canada HP's registration TMA1216904 also covers "downloadable computer game software" and "computer game software" ([CIPO record](https://ised-isde.canada.ca/cipo/trademark-search/pdf/2088484?lang=eng)). This is the closest collision: gaming hardware is next door to a game engine, and in Canada the goods include game software.
- HP has since folded its gaming laptops into the HyperX OMEN brand, and Victus no longer appears in its current gaming line-up ([HP Tech Takes](https://www.hp.com/us-en/tech-takes/gaming/best/best-hp-gaming-laptop-brands.html)), but the registrations are live and HP's store still lists [Victus laptops](https://www.hp.com/us-en/shop/vwa/laptops/brand=Victus-by-HP).
- Science Applications International Corporation (SAIC): VICTUS, US serial 98941630, pending in classes 9 and 42 for software that detects and tracks drones ([Trademarkia record](https://www.trademarkia.com/victus-98941630)).
- Other live VICTUS marks are in unrelated fields: baseball bats ([Victus Sports, now Marucci](https://furm.com/trademarks/victus-88158914)), nutritional products ([Victus, Inc.](https://furm.com/trademarks/victus-76613862)) and DSM ([DSM IP Assets](https://furm.com/trademarks/victus-86077222)). The USPTO's appeal board lists many VICTUS, INC. proceedings, mostly about health products ([TTABVUE](https://ttabvue.uspto.gov/ttabvue/v?pnam=Victus,%20Inc%20%20)).

Software and games:

- [Victus Technologies](https://robotwar.io/companies/victus/) makes navigation and autonomy software for drones ([LinkedIn](https://www.linkedin.com/company/victustech)).
- [sporeball/victus](https://github.com/sporeball/victus) is a small zero-dependency JavaScript game framework, about 24 stars. It is the only other game framework found with the name.
- Apps: a habit tracker, Victus: Discipline & Habits, on the [App Store](https://apps.apple.com/us/app/victus-discipline-habits/id6754204999) and [Google Play](https://play.google.com/store/apps/details?id=com.victus.app&hl=en_US), and another [Victus App](https://apps.apple.com/fr/app/victus-app/id6444440218).
- Games: Victus is the main character of *Elta: Defy All Gods*, an action platformer out on 2 February 2027 ([Analog Stick Gaming](https://www.analogstickgaming.com/news/elta-defy-all-gods)); and Victus Games is a small studio in Sofia ([ContactOut](https://contactout.com/company/Victus-Games-99707)).

## Alternatives checked

Each candidate was checked by web search, by trademark-search sites and by a GitHub repository search (`<name> in:name`, December 2026). Most are V-names, so the mark and Vix could stay the same. "Repos" is the number of GitHub repositories with the word in their name.

| Candidate | Idea | What already uses it | Repos | Verdict |
|---|---|---|---|---|
| VICTUS Engine | Keep the name, always qualified | See above | 890 for "victus" | Recommended |
| Vixel | V + pixel/voxel, and the mascot's name | [Vixel Lab](https://www.vixel.be/) (measurement software), [Vixel](https://getvixel.com/) (interactive video), [Vixel AI](https://www.vixelai.com/) (AI films), [wwwtyro/vixel](https://raw.githubusercontent.com/wwwtyro/vixel/master/README.md) (a WebGL voxel path tracer), and old VIXEL marks of Vixel Corporation and a 2014 VIXEL mark ([Furm](https://furm.com/trademarks/keywords/vixel)) | 199, none an engine | Best fit if renaming; needs clearance |
| Voxstep | Voxel + the four steps | [Voxstep](https://voxstep.com/) (shoe soles), a Sydney dance company whose show runs in a game engine ([Dance Informa](https://danceinforma.com.au/articles/step-into-voxsteps-magical-garden-of-sound/)) | not checked | Fairly free, but sounds like footwear |
| Vorn | Short, hard, coined | [Vorn](https://joinvorn.com/press) (AI agent platform), [vorn-run/vorn](https://github.com/vorn-run/vorn/tree/v0.8.0-beta.16), [VORN](https://www.vorn.swiss/about-us) (a Swiss sportswear brand), a pending VORN mark for furniture ([TrademarkElite](https://www.trademarkelite.com/trademark/trademark-detail/99780144/VORN)) | 677 | Crowded in software |
| Vireo | A small songbird | [Vireo](https://www.vireo-app.com/) (agency software), [Vireo Software](https://www.vireosoftware.com/), several pending VIREO marks for software ([Furm](https://furm.com/trademarks/keywords/vireo)) | 1137 | Crowded |
| Vyxel | Spelling variant of Vixel | [Vyxel](https://vyxelapp.com/) (video app), [Vyxel](https://www.vyxel.io/) | not checked | Crowded, and hard to spell |
| Valta | From "valta" (Finnish for power) | [Valta](https://valta.si/) (notes app), a VALTA mark in classes 9 and 42 ([Furm](https://furm.com/trademarks/valta-85786994)) | 227 | Registered in software |
| Vexil | From vexillum, a banner | [Vexil](https://vexil.io/), a company that makes apps and games; [Vexil](https://www.vexilhq.com/) (AI security) | 354 | Rejected: a game company |
| Voxen | Voxel + -en | [VOXEN](https://voxigen.io/en/games/voxen), a voxel shooter game; [Voxen](https://www.voxen.tech/) (voice agents) | 299 | Rejected: a game |
| Vyre | Short, fiery | [Vyre](https://vyre.run/) (open-source agent app), [Vyre](https://playvyre.com/download) (a Vulkan/Metal online game) | 405 | Rejected: a game |
| Veyra | Soft, coined | [Veyra Engine](https://www.veyraengine.io/) and [Veyra Studio, "an engine for the moving web"](https://veyra-studio.github.io/) | not checked | Rejected: another engine |
| Vantum | Vantage + -um | [Vantum](https://distrowatch.com/table.php?distribution=vantum) (a Linux distribution), the [Herman Miller x Logitech G Vantum](https://www.logitechg.com/en-eu/discover/partnerships/herman-miller-vantum) gaming chair | not checked | Rejected: gaming product |
| Vixa | Short for Vix | [VIXA Voice Intelligence Engine](https://vixaengine.com/), [Vixa by Gallup](https://www.gallup.com/716978/vixa.aspx) (a business score) | not checked | Rejected: crowded |
| Stepforge | The four steps, forged | [StepForge](https://stepforge.dev/) (open-source guide recorder), [StepForge3D](https://www.stepforge3d.com/), [StepForge](https://stepforge.pro/) (step-counter games) | 37 | Rejected: crowded, and loses the V |

Also rejected: Verso, because a hobby engine called VersoGameEngine already exists on GitHub.

## If the owner decides to rename

1. Choose before the first tagged release, while there are few outside users.
2. Pick a coined V-name of two syllables, easy to say, with no software or game use found in a web search, a GitHub search, the [USPTO search](https://www.uspto.gov/trademarks/search) and the [Canadian trademark database](https://ised-isde.canada.ca/cipo/trademark-search/), and then have a lawyer run a clearance search in classes 9 (downloadable software) and 42 (software services).
3. Keep the mark and Vix: both are built on the V, not on the word.
4. Rename in one planned change, recorded in an ADR: C++ namespaces and include paths (`victus::`, `victus/`), CMake targets and options, the `victus` and `victus_player` executables, project and scene file extensions (with a loader that still reads the old ones), the Luau API, the website, every document, the wordmark paths and every brand render.
