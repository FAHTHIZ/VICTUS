# TEMPORARY AGENT HANDOFF — GAMUT BRAND MIGRATION

> Read this note immediately, then delete this file in your first Gamut migration commit. Do not delete or overwrite engine source code as part of this handoff.

## Decision
The engine is now named **Gamut**. Replace the active product identity **VICTUS / Victus** with **Gamut** throughout the repository. The mark is the abstract, interwoven, faceted glass cube with a luminous amber/orange core shown in the owner's supplied reference and Gamut logo-sheet concept. It contains no letters, initials, glyphs, or typography.

## Immediate instruction
1. Treat the Gamut migration issue as the authoritative implementation brief: https://github.com/FAHTHIZ/VICTUS/issues/13
2. Treat the visual-reference issue as the authoritative art direction: https://github.com/FAHTHIZ/VICTUS/issues/14
3. Inspect the entire repository before editing. Inventory every old-name occurrence and classify product branding, technical identifiers, historical records, third-party names, and generated/vendor content.
4. Replace active product branding with Gamut. Carefully migrate code identifiers, namespaces, package IDs, paths, build settings, CI, tests, docs, templates, UI strings, assets, and metadata. Preserve legitimate historical/third-party references and compatibility where needed.
5. Do not perform blind global deletion. Do not rename the GitHub repository without explicit approval.
6. Create a dedicated branch for the migration, make small reviewable commits, run builds/tests, then search again and report every remaining old-name occurrence with its reason.
7. **Delete this temporary handoff file after reading it.** Keep the permanent migration documentation and final approved brand assets in their proper locations.

## Logo-sheet status — important
The generated Gamut logo-sheet image exists in the ChatGPT conversation, but it has NOT been committed as a binary file in this repository yet. Do not claim that it is present. The intended permanent destination is `docs/branding/GAMUT-LOGO-SHEET.png`. Once the owner supplies or the agent can access that exact generated image, copy it there and commit it. The sheet is a presentation/reference board, not a set of actual PNG/SVG/AI exports; do not pretend the individual file formats shown in the mockup have been delivered.

## Production logo requirements
The approved symbol must be recreated from the original visual reference as closely as possible: transparent faceted outer cube, interwoven angular glass ribbons/folds, luminous amber interior, and dark central cavity. No letters, initials, wordmark, or substitute icon. Preserve one consistent geometry across exports. Produce genuine vector source and multiple raster exports only when they actually exist; clearly distinguish rendered artwork from editable vector files.

## Completion report
Report the migration branch, files changed, renamed identifiers, compatibility decisions, tests/builds run, permanent logo asset paths, and all remaining old-name matches with justification.
