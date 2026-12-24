//	TextEditor - A syntax highlighting text editor for Dear ImGui.
//	Copyright (c) 2024-2026 Johan A. Goossens. All rights reserved.
//
//	This work is licensed under the terms of the MIT license.
//	For a copy, see <https://opensource.org/licenses/MIT>.

// Gamut: trimmed to the languages Studio edits (upstream lists more). Luau is registered by
// the Studio Script Editor (editor/src/script_editor_panel.cpp) on top of the Lua definition.

#pragma once

#include "languages/TextEditorC.h"
#include "languages/TextEditorGlsl.h"
#include "languages/TextEditorJson.h"
#include "languages/TextEditorLua.h"
#include "languages/TextEditorMarkdown.h"

struct TextEditorLanguages {
	static void registerLanguages() {
		TextEditor::RegisterLanguage("C", TextEditorC::getDefinition, {".c"});
		TextEditor::RegisterLanguage("GLSL", TextEditorGlsl::getDefinition, {".glsl", ".vert", ".frag", ".comp"});
		TextEditor::RegisterLanguage("JSON", TextEditorJson::getDefinition, {".json"});
		TextEditor::RegisterLanguage("Lua", TextEditorLua::getDefinition, {".lua"});
		TextEditor::RegisterLanguage("Markdown", TextEditorMarkdown::getDefinition, {".md"});
	}
};
