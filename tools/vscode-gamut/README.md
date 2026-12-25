# Gamut Script Debugger for VS Code

> Author's note: Breakpoints in your Luau scripts, from VS Code. Set one, press F5, and enjoy
> finding out that the bug was a typo.

Debugs a project's Luau scripts through `gamut debug-adapter` (Debug Adapter Protocol over stdio,
ADR-0099). The game runs headless (the same simulation as `gamut simulate`).

Install for development: copy or symlink this folder into `~/.vscode/extensions/gamut-debug`,
or open it in VS Code and press F5. Set `gamut.executable` if `gamut` is not on PATH.

`launch.json`:

```json
{ "type": "gamut", "request": "launch", "name": "Debug Gamut scripts",
  "project": "${workspaceFolder}", "frames": 0, "stopOnEntry": false }
```

Supported: line, conditional and hit-count breakpoints, logpoints, stop on uncaught script errors,
step over/in/out, pause, call stack, locals/upvalues/table expansion, watch and hover evaluation,
editing locals. Other editors with DAP support (Neovim nvim-dap, Zed, Helix) can run
`gamut debug-adapter` the same way.

For completion and unknown-name checks, install the luau-lsp extension: Gamut projects contain
`gamut.d.luau` and `.vscode/settings.json` that load the engine API into it (ADR-0434;
`gamut script-api --luau-defs <project>` refreshes the file after an engine upgrade).
