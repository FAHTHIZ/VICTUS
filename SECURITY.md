# Security policy

> Author's note: Gamut loads files from strangers (models, scenes, saves, packs) and talks to the
> network, so it is a real attack surface even before 1.0. If you find a way to make it do
> something it shouldn't, thank you, and please tell me quietly first.

Gamut is early-stage software. Don't assume production security guarantees yet.

## Reporting a vulnerability

Use GitHub's [private vulnerability reporting](https://github.com/FAHTHIZ/gamut/security/advisories/new).
Please don't open a public issue or publish exploit details for something that isn't fixed yet.

A useful report includes:

- the affected commit and platform
- safe steps to reproduce it
- what you expected and what happened
- the impact, and whether project files or user data can be affected

## What counts as sensitive

Asset import and archive extraction; project, scene and save deserialisation; scripts and plugins;
anything that touches the network; paths and the filesystem; the build and cook pipelines and
downloaded dependencies. Treat all external input as untrusted. Sizes, paths, versions, references
and decompression limits get validated, and imported content is never executed during inspection.

## Supported versions and response times

Before 1.0.0, only the latest release (and `main`) gets security fixes. Private reports are
acknowledged within 3 working days, and fixes ship as patch releases with a published advisory. The
full procedure, including how dependency advisories are handled, is in
[docs/RELEASE_PROCESS.md](docs/RELEASE_PROCESS.md#security-response).

Crash reports and diagnostics bundles never leave your machine unless you send them. See
[docs/DIAGNOSTICS.md](docs/DIAGNOSTICS.md) for what they contain.
