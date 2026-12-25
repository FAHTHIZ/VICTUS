# Getting help

> Author's note: there is no support team. There is me, a CI runner that never sleeps, and these
> docs. Between the three of us, most questions have an answer somewhere below.

| You want to... | Go here |
|---|---|
| Build the engine and make a first game | [Getting the engine](README.md#getting-the-engine), then [Getting started](docs/GETTING_STARTED.md) |
| Make a game without code | [User guide](docs/USER_GUIDE.md) and [Four ways to build a game](README.md#four-ways-to-build-a-game) |
| Script gameplay in Luau or graphs | [Luau script reference](docs/SCRIPT_REFERENCE.md) and [Script API](docs/SCRIPT_API.md) |
| Extend the engine or Studio | [Plugins](docs/PLUGINS.md) and [Architecture](docs/ARCHITECTURE.md) |
| Know what works today | [Known limitations](docs/KNOWN_LIMITATIONS.md) and [Platform support](docs/PLATFORM_SUPPORT.md) |
| Diagnose a crash | [Diagnostics](docs/DIAGNOSTICS.md) |
| Ask a question or show what you made | [Discussions](https://github.com/FAHTHIZ/gamut/discussions) |
| Report a bug | [Bug report](https://github.com/FAHTHIZ/gamut/issues/new?template=bug_report.yml) |
| Suggest a feature | [Feature idea](https://github.com/FAHTHIZ/gamut/issues/new?template=feature_request.yml) |
| Report a vulnerability | Privately, as described in [SECURITY.md](SECURITY.md) |

A good bug report has the commit (`gamut version` prints it), your OS and GPU, and the shortest
steps that make it happen. "It broke" is a start; "it broke after step 3 on lavapipe" is a fix.

Crash reports and diagnostics bundles stay on your machine unless you send them. They can contain
file paths and project names, so read [Diagnostics](docs/DIAGNOSTICS.md) before you attach one to a
public issue.
