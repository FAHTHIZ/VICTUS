// SPDX-License-Identifier: Apache-2.0
// Starts `gamut debug-adapter` (ADR-0099) for "gamut" debug sessions.
const vscode = require("vscode");

function activate(context) {
    context.subscriptions.push(
        vscode.debug.registerDebugAdapterDescriptorFactory("gamut", {
            createDebugAdapterDescriptor() {
                const exe = vscode.workspace.getConfiguration("gamut").get("executable") || "gamut";
                return new vscode.DebugAdapterExecutable(exe, ["debug-adapter"]);
            },
        }),
        vscode.debug.registerDebugConfigurationProvider("gamut", {
            resolveDebugConfiguration(folder, config) {
                if (!config.type && !config.request && !config.name) {
                    config.type = "gamut";
                    config.request = "launch";
                    config.name = "Debug Gamut scripts";
                }
                if (!config.project && folder) config.project = folder.uri.fsPath;
                return config;
            },
        })
    );
}

function deactivate() {}

module.exports = { activate, deactivate };
