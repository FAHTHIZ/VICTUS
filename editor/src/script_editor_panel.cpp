// SPDX-License-Identifier: Apache-2.0
// Studio Script Editor (ADR-0978): scripts and other text files edited inside Studio, built
// on ImGuiColorTextEdit (third_party/imgui_color_text_edit, MIT). Tabs, Luau/GLSL/JSON/Markdown
// colouring, every syntax error and Gamut-aware warnings while typing (script::analyze_script),
// autocomplete from the live script API, find and replace, go to line or symbol, breakpoints
// in the gutter (shared with the Script Debugger) and saving that hot-reloads the script.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/fs.hpp"
#include "gamut/script/analysis.hpp"
#include "gamut/script/api.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include "TextEditor.h"
#include "languages/TextEditorLua.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

namespace gamut::editor {

namespace tk = ui::tokens;
namespace sfs = std::filesystem;

namespace {

// TextEditor positions count glyphs; the Luau parser counts UTF-8 bytes.
std::size_t glyph_to_byte(std::string_view line, std::size_t glyph) {
    std::size_t b = 0;
    for (std::size_t g = 0; g < glyph && b < line.size(); ++g) {
        ++b;
        while (b < line.size() && (static_cast<unsigned char>(line[b]) & 0xC0u) == 0x80u) ++b;
    }
    return b;
}
// A reference description without Markdown: code spans lose their backticks, links keep their text.
std::string plain_markdown(std::string_view md) {
    std::string out;
    out.reserve(md.size());
    for (std::size_t i = 0; i < md.size(); ++i) {
        const char c = md[i];
        if (c == '`') continue;
        if (c == ']' && i + 1 < md.size() && md[i + 1] == '(') {
            const std::size_t close = md.find(')', i);
            if (close != std::string_view::npos) {
                i = close;
                continue;
            }
        }
        if (c == '[' && md.find("](", i) != std::string_view::npos) continue;
        if (c == '*' && i + 1 < md.size() && md[i + 1] == '*') {
            ++i;
            continue;
        }
        out += c;
    }
    return out;
}

void draw_api_doc(const script::ApiDoc& doc, std::string_view active = {}) {
    // `active` is a view into doc.signature (SignatureHelp::parameter).
    const std::string_view sig = doc.signature;
    const char* b = sig.data();
    if (!active.empty() && active.data() >= b && active.data() + active.size() <= b + sig.size()) {
        const auto off = static_cast<std::size_t>(active.data() - b);
        ImGui::TextUnformatted(b, b + off);
        ImGui::SameLine(0, 0);
        ImGui::PushStyleColor(ImGuiCol_Text, tk::kInfo);
        ImGui::TextUnformatted(active.data(), active.data() + active.size());
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 0);
        ImGui::TextUnformatted(active.data() + active.size(), b + sig.size());
    } else {
        ImGui::TextUnformatted(b, b + sig.size());
    }
    if (!doc.text.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, tk::kTextMuted);
        ImGui::TextUnformatted(plain_markdown(doc.text).c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
}

std::size_t byte_to_glyph(std::string_view line, std::size_t byte) {
    std::size_t g = 0;
    for (std::size_t b = 0; b < byte && b < line.size(); ++b)
        if ((static_cast<unsigned char>(line[b]) & 0xC0u) != 0x80u) ++g;
    return g;
}

double now_seconds() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

std::string lower_ext(std::string_view file) {
    std::string e = fs::Path(std::string(file)).extension().string();
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

bool is_luau(std::string_view file) {
    const std::string e = lower_ext(file);
    return e == ".luau" || e == ".lua";
}

// Luau: the Lua definition plus Luau's keywords and the libraries scripts can use.
TextEditor::Language* luau_language() {
    static TextEditor::Language language = [] {
        TextEditor::Language l = *TextEditorLua::getDefinition();
        l.name.clear(); // completed by the registry
        l.extensions.clear();
        l.preprocessorMarker2Index.clear();
        l.preprocessorIndex2Marker.clear();
        l.preprocessorStart2End.clear();
        l.codeblockMarker2Id.clear();
        l.codeblockStart2End.clear();
        for (const auto k : script::luau_keywords()) l.keywords.insert(std::string(k));
        l.keywords.erase("goto"); // not a Luau keyword
        for (const auto g : script::luau_builtin_globals()) l.identifiers.insert(std::string(g));
        if (auto doc = script::describe_api()) {
            if (auto symbols = script::api_symbols(*doc)) {
                for (const std::string& s : *symbols) {
                    if (s.find_first_of(".:") != std::string::npos && !s.starts_with("Entity") && !s.starts_with("Bridge") &&
                        !s.starts_with("callback")) {
                        l.identifiers.insert(s.substr(0, s.find('.')));
                    } else if (s.find_first_of(".:") == std::string::npos) {
                        l.identifiers.insert(s);
                    }
                }
            }
        }
        l.keywordBlocks.emplace_back("then", "end");
        return l;
    }();
    return &language;
}

const TextEditor::Language* language_for(std::string_view file) {
    static bool registered = false;
    if (!registered) {
        (void)TextEditor::LookupLanguage("Lua"); // registers the built-in languages first
        TextEditor::RegisterLanguage("Luau", luau_language, {".luau"});
        registered = true;
    }
    if (is_luau(file)) return TextEditor::LookupLanguage("Luau");
    const std::string e = lower_ext(file);
    if (e == ".vshader" || e == ".glsl" || e == ".vert" || e == ".frag" || e == ".comp") return TextEditor::LookupLanguage("GLSL");
    return TextEditor::LookupLanguageByExtension(e);
}

ImU32 col(const ImVec4& c, float alpha = 1.0f) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

constexpr const char* kKindLabel[] = {"keyword", "function", "method", "property", "library", "callback", "name"};

} // namespace

struct Editor::ScriptEditorState {
    struct Tab {
        std::string key;     // assets-relative when under assets/, else project-relative
        fs::Path path;       // absolute
        TextEditor editor;
        std::string saved_text;
        std::size_t seen_undo{0};
        bool modified{false};
        bool luau{false};
        sfs::file_time_type disk_time{};
        bool disk_changed{false};
        script::ScriptAnalysis analysis;
        bool analysis_stale{true};
        double edited_at{0};
        int go_line{0}, go_column{0};
        bool focus{false};
    };
    std::vector<std::unique_ptr<Tab>> tabs;
    int active{-1};
    int select{-1}; // tab to bring to front next frame
    std::set<std::string> api;
    bool api_loaded{false};
    TextEditor::AutoCompleteConfig autocomplete;
    double next_poll{0};
    std::string goto_text, symbol_filter;
    bool open_goto{false}, open_symbols{false};
    std::string confirm_close; // key of a modified tab waiting for Save / Don't Save
    // Symbol navigation (ADR-1149): the symbol the References and Rename popups are about.
    bool open_refs{false}, open_rename{false};
    script::SymbolInfo nav;
    int nav_line{0}, nav_column{0};
    std::string rename_text, rename_error;
    bool show_problems{true};
    // Hover documentation (ADR-1150): the glyph under the mouse and since when it has been there.
    TextEditor::DocPos hover_pos{};
    double hover_since{0};

    const std::set<std::string>& script_api() {
        if (!api_loaded) {
            api_loaded = true;
            if (auto doc = script::describe_api())
                if (auto s = script::api_symbols(*doc)) api = std::move(*s);
        }
        return api;
    }
    Tab* find(std::string_view key) {
        for (auto& t : tabs)
            if (t->key == key) return t.get();
        return nullptr;
    }
    int index_of(const Tab* tab) const {
        for (std::size_t i = 0; i < tabs.size(); ++i)
            if (tabs[i].get() == tab) return static_cast<int>(i);
        return -1;
    }
    // Brings dirty/undo state up to date after the text may have changed.
    void sync(Tab& t) {
        const std::size_t undo = t.editor.GetUndoIndex();
        if (undo == t.seen_undo) return;
        t.seen_undo = undo;
        t.modified = t.editor.GetText() != t.saved_text;
        t.analysis_stale = true;
        t.edited_at = now_seconds();
    }
    void analyse(Tab& t) {
        if (!t.analysis_stale) return;
        t.analysis_stale = false;
        t.editor.ClearMarkers();
        t.editor.ClearSquiggles();
        if (!t.luau) {
            t.analysis = {};
            return;
        }
        t.analysis = script::analyze_script(t.editor.GetText(), script_api());
        for (const script::ScriptDiagnostic& d : t.analysis.diagnostics) {
            const bool err = d.severity == script::DiagnosticSeverity::Error;
            const ImVec4 c = err ? tk::kDanger : tk::kWarning;
            const std::size_t line = static_cast<std::size_t>(std::max(1, d.line) - 1);
            t.editor.AddMarker(line, col(c, 0.55f), col(c, 0.10f), d.message, d.message);
            const std::size_t start = static_cast<std::size_t>(std::max(1, d.column) - 1);
            const std::size_t end = d.end_column > d.column ? static_cast<std::size_t>(d.end_column - 1) : start + 1;
            t.editor.AddSquiggle(TextEditor::DocPos(line, start), TextEditor::DocPos(line, end), err ? 0 : 1, col(c), d.message);
        }
    }
};

Editor::ScriptEditorState& Editor::script_editor_state() const {
    if (!script_editor_) script_editor_ = std::make_shared<ScriptEditorState>();
    return *script_editor_;
}

bool Editor::script_editor_supports(std::string_view file) noexcept {
    static constexpr std::string_view kText[] = {".luau", ".lua",  ".vshader", ".glsl", ".vert", ".frag", ".comp", ".json", ".md",
                                                 ".txt",  ".csv",  ".cfg",     ".ini",  ".toml", ".yaml", ".yml",  ".xml",  ".vproject"};
    const std::string e = lower_ext(file);
    return std::ranges::find(kText, std::string_view(e)) != std::end(kText);
}

void Editor::set_studio_script_editor(bool on) {
    if (on == studio_script_editor_) return;
    studio_script_editor_ = on;
    save_preferences();
}

Status Editor::open_script(std::string_view file, int line, int column) {
    if (studio_script_editor_ && script_editor_supports(file) && !resolve_project_file(file).empty())
        return edit_in_studio(file, line, column);
    return open_in_code_editor(file, line, column);
}

Status Editor::edit_in_studio(std::string_view file, int line, int column) {
    const fs::Path path = resolve_project_file(file);
    if (path.empty()) return make_error(ErrorCode::NotFound, std::format("{} is not a file in this project", file));
    if (!script_editor_supports(path.string()))
        return make_error(ErrorCode::InvalidArgument, std::format("{} is not a text file the Script Editor can edit", file));
    std::string key;
    if (db_) {
        const auto rel = path.lexically_relative(db_->assets_dir());
        if (!rel.empty() && *rel.begin() != "..") key = rel.generic_string();
    }
    if (key.empty() && project_) key = path.lexically_relative(project_->root()).generic_string();
    if (key.empty()) key = path.generic_string();

    ScriptEditorState& st = script_editor_state();
    ScriptEditorState::Tab* tab = st.find(key);
    if (!tab) {
        auto text = fs::read_text(path, 16u << 20);
        if (!text) return std::move(text).error();
        auto t = std::make_unique<ScriptEditorState::Tab>();
        t->key = key;
        t->path = path;
        t->luau = is_luau(key);
        t->editor.SetLanguage(language_for(key));
        t->editor.SetPalette(TextEditor::GetDarkPalette());
        t->editor.SetTabSize(4);
        t->editor.SetInsertSpacesOnTabs(true);
        t->editor.SetShowMatchingBrackets(true);
        t->editor.SetCompletePairedGlyphs(true);
        t->editor.SetLineFoldingEnabled(true);
        t->editor.SetShowScrollbarMiniMapEnabled(true);
        t->editor.SetText(*text);
        t->saved_text = t->editor.GetText();
        t->seen_undo = t->editor.GetUndoIndex();
        std::error_code ec;
        t->disk_time = sfs::last_write_time(path, ec);
        if (t->luau) {
            st.autocomplete.triggerCodePoints = ".:";
            st.autocomplete.callback = [this](TextEditor::AutoCompleteState& s) {
                ScriptEditorState& es = script_editor_state();
                if (es.active < 0 || es.active >= static_cast<int>(es.tabs.size())) return;
                ScriptEditorState::Tab& at = *es.tabs[static_cast<std::size_t>(es.active)];
                const std::string line_text = at.editor.GetLineText(s.searchTermEnd.line);
                const std::string before = line_text.substr(0, std::min(line_text.size(), static_cast<std::size_t>(s.searchTermEnd.index)));
                s.suggestions.clear();
                s.labels.clear();
                for (const script::Completion& c : script::complete_script(at.editor.GetText(), before, es.script_api(), 30)) {
                    s.suggestions.push_back(c.text);
                    s.labels.push_back(std::format("{:<22} {}", c.text, kKindLabel[static_cast<int>(c.kind)]));
                }
            };
            t->editor.SetAutoCompleteConfig(&st.autocomplete);
            // Breakpoints in the gutter, shared with the Script Debugger.
            t->editor.SetLineDecorator(2, [this, k = key](TextEditor::Decorator& d) {
                const int bp_line = static_cast<int>(d.line) + 1;
                bool set = false;
                if (auto it = breakpoints_.find(k); it != breakpoints_.end())
                    set = std::ranges::any_of(it->second, [&](const script::SourceBreakpoint& b) { return b.line == bp_line; });
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("##bp", ImVec2(d.width, d.height))) (void)toggle_breakpoint(k, bp_line);
                const bool hovered = ImGui::IsItemHovered();
                if (set || hovered) {
                    const float r = d.height * 0.3f;
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + d.width * 0.5f, p.y + d.height * 0.5f), r,
                                                                col(tk::kDanger, set ? 1.0f : 0.35f));
                }
                if (hovered) kit::tooltip(set ? "Remove breakpoint" : "Add breakpoint (stops the game here during Play)");
            });
        }
        st.tabs.push_back(std::move(t));
        tab = st.tabs.back().get();
    }
    if (line > 0) {
        tab->go_line = line;
        tab->go_column = std::max(column, 1);
        tab->editor.SetCursor(TextEditor::DocPos(static_cast<std::size_t>(line - 1), static_cast<std::size_t>(tab->go_column - 1)));
        tab->editor.ScrollToLine(static_cast<std::size_t>(line - 1));
    }
    tab->focus = true;
    st.active = st.index_of(tab);
    st.select = st.active;
    show_script_editor_ = true;
    return {};
}

std::vector<std::string> Editor::open_scripts() const {
    std::vector<std::string> out;
    if (!script_editor_) return out;
    for (const auto& t : script_editor_->tabs) out.push_back(t->key);
    return out;
}

std::string Editor::active_script() const {
    if (!script_editor_) return {};
    const auto& st = *script_editor_;
    return st.active >= 0 && st.active < static_cast<int>(st.tabs.size()) ? st.tabs[static_cast<std::size_t>(st.active)]->key : std::string();
}

bool Editor::script_modified(std::string_view file) const {
    if (!script_editor_) return false;
    auto* t = script_editor_->find(file);
    if (!t) return false;
    script_editor_->sync(*t);
    return t->modified;
}

std::size_t Editor::modified_script_count() const {
    if (!script_editor_) return 0;
    std::size_t n = 0;
    for (auto& t : script_editor_->tabs) {
        script_editor_->sync(*t);
        n += t->modified ? 1 : 0;
    }
    return n;
}

std::string Editor::script_text(std::string_view file) const {
    if (!script_editor_) return {};
    auto* t = script_editor_->find(file);
    return t ? t->editor.GetText() : std::string();
}

Status Editor::set_script_text(std::string_view file, std::string_view text) {
    ScriptEditorState& st = script_editor_state();
    auto* t = st.find(file);
    if (!t) return make_error(ErrorCode::NotFound, std::format("{} is not open in the Script Editor", file));
    t->editor.ReplaceAllText(text);
    st.sync(*t);
    t->analysis_stale = true;
    return {};
}

Status Editor::save_script(std::string_view file) {
    ScriptEditorState& st = script_editor_state();
    ScriptEditorState::Tab* t = nullptr;
    if (file.empty()) {
        if (st.active >= 0 && st.active < static_cast<int>(st.tabs.size())) t = st.tabs[static_cast<std::size_t>(st.active)].get();
    } else {
        t = st.find(file);
    }
    if (!t) return make_error(ErrorCode::NotFound, "no such script tab");
    const std::string text = t->editor.GetText();
    GAMUT_TRY_STATUS(fs::write_atomic(t->path, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())));
    t->saved_text = text;
    t->seen_undo = t->editor.GetUndoIndex();
    t->modified = false;
    t->disk_changed = false;
    std::error_code ec;
    t->disk_time = sfs::last_write_time(t->path, ec);
    if (db_) (void)db_->refresh(); // the running game and the asset browser see the new text
    if (t->luau) {
        st.analyse(*t);
        if (const std::size_t errors = t->analysis.error_count())
            notify(std::format("Saved {} with {} syntax error{}; it will not run until fixed", t->key, errors, errors == 1 ? "" : "s"), true);
    }
    return {};
}

Status Editor::save_all_scripts() {
    if (!script_editor_) return {};
    for (auto& t : script_editor_->tabs) {
        script_editor_->sync(*t);
        if (t->modified) GAMUT_TRY_STATUS(save_script(t->key));
    }
    return {};
}

Status Editor::close_script(std::string_view file, bool discard) {
    if (!script_editor_) return make_error(ErrorCode::NotFound, "no such script tab");
    ScriptEditorState& st = *script_editor_;
    auto* t = st.find(file);
    if (!t) return make_error(ErrorCode::NotFound, std::format("{} is not open", file));
    st.sync(*t);
    if (t->modified && !discard)
        return make_error(ErrorCode::InvalidArgument, std::format("{} has unsaved changes", file));
    const int i = st.index_of(t);
    st.tabs.erase(st.tabs.begin() + i);
    if (st.active >= static_cast<int>(st.tabs.size())) st.active = static_cast<int>(st.tabs.size()) - 1;
    st.select = st.active;
    return {};
}

Status Editor::revert_script(std::string_view file) {
    ScriptEditorState& st = script_editor_state();
    auto* t = st.find(file);
    if (!t) return make_error(ErrorCode::NotFound, std::format("{} is not open", file));
    auto text = fs::read_text(t->path, 16u << 20);
    if (!text) return std::move(text).error();
    t->editor.SetText(*text);
    t->saved_text = t->editor.GetText();
    t->seen_undo = t->editor.GetUndoIndex();
    t->modified = false;
    t->disk_changed = false;
    t->analysis_stale = true;
    std::error_code ec;
    t->disk_time = sfs::last_write_time(t->path, ec);
    return {};
}

script::ScriptAnalysis Editor::script_analysis(std::string_view file) const {
    if (!script_editor_) return {};
    auto* t = script_editor_->find(file);
    if (!t) return {};
    script_editor_->sync(*t);
    script_editor_->analyse(*t);
    return t->analysis;
}

std::pair<int, int> Editor::script_cursor(std::string_view file) const {
    if (!script_editor_) return {0, 0};
    auto* t = script_editor_->find(file);
    if (!t) return {0, 0};
    const auto p = t->editor.GetMainCursorPosition();
    const std::string text = t->editor.GetLineText(p.line);
    return {static_cast<int>(p.line) + 1, static_cast<int>(glyph_to_byte(text, p.index)) + 1};
}

bool Editor::script_changed_on_disk(std::string_view file) const {
    if (!script_editor_) return false;
    auto* t = script_editor_->find(file);
    return t && t->disk_changed;
}

void Editor::poll_script_files() {
    if (!script_editor_) return;
    ScriptEditorState& st = *script_editor_;
    for (auto& t : st.tabs) {
        std::error_code ec;
        const auto time = sfs::last_write_time(t->path, ec);
        if (ec || time == t->disk_time) continue;
        auto text = fs::read_text(t->path, 16u << 20);
        if (!text) continue;
        if (*text == t->saved_text) {
            t->disk_time = time;
            continue;
        }
        st.sync(*t);
        if (!t->modified) {
            (void)revert_script(t->key); // nothing to lose: follow the file
        } else {
            t->disk_changed = true;
            t->disk_time = time; // ask once per external change
        }
    }
}

void Editor::draw_script_editor() {
    script_editor_focused_ = false;
    if (!show_script_editor_) return;
    ImGui::SetNextWindowSize(ImVec2(820, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::ScriptEditor), &show_script_editor_, ImGuiWindowFlags_MenuBar)) {
        ImGui::End();
        return;
    }
    ScriptEditorState& st = script_editor_state();
    script_editor_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (const double now = now_seconds(); now >= st.next_poll) {
        st.next_poll = now + 1.0;
        poll_script_files();
    }
    ScriptEditorState::Tab* cur =
        st.active >= 0 && st.active < static_cast<int>(st.tabs.size()) ? st.tabs[static_cast<std::size_t>(st.active)].get() : nullptr;
    bool go_definition_at_cursor = false; // F12 or Go > Go to Definition (ADR-1149)

    // Menu bar: file actions, edit, navigation.
    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("New Script...")) {
                if (auto id = create_script(); id) {
                    if (const auto* rec = db_ ? db_->find(*id) : nullptr) (void)edit_in_studio(rec->path);
                } else {
                    notify(id.error().message, true);
                }
            }
            if (ImGui::MenuItem("Save", "Ctrl+S", false, cur != nullptr))
                if (auto s = save_script(); !s) notify(s.error().message, true);
            if (ImGui::MenuItem("Save All", "Ctrl+Shift+S", false, modified_script_count() > 0))
                if (auto s = save_all_scripts(); !s) notify(s.error().message, true);
            if (ImGui::MenuItem("Revert to Saved", nullptr, false, cur && cur->modified)) (void)revert_script(cur->key);
            ImGui::Separator();
            if (ImGui::MenuItem("Open in External Editor", nullptr, false, cur != nullptr)) {
                const auto [l, c] = script_cursor(cur->key);
                if (auto s = open_in_code_editor(cur->path.string(), l, c); !s) notify(s.error().message, true);
            }
            if (ImGui::MenuItem("Show in Folder", nullptr, false, cur != nullptr)) (void)show_in_file_manager(cur->path.string());
            if (ImGui::MenuItem("Close Tab", "Ctrl+W", false, cur != nullptr)) st.confirm_close = cur->key;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit", cur != nullptr)) {
            TextEditor& e = cur->editor;
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, e.CanUndo())) e.Undo();
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, e.CanRedo())) e.Redo();
            ImGui::Separator();
            if (ImGui::MenuItem("Cut", "Ctrl+X")) e.Cut();
            if (ImGui::MenuItem("Copy", "Ctrl+C")) e.Copy();
            if (ImGui::MenuItem("Paste", "Ctrl+V")) e.Paste();
            if (ImGui::MenuItem("Select All", "Ctrl+A")) e.SelectAll();
            ImGui::Separator();
            if (ImGui::MenuItem("Find / Replace", "Ctrl+F")) e.OpenFindReplaceWindow();
            if (ImGui::MenuItem("Select Next Occurrence", "Ctrl+D")) e.AddNextOccurrence();
            ImGui::Separator();
            // These keys were always bound by the text editor; the menu makes them discoverable.
            if (ImGui::MenuItem("Toggle Line Comment", "Ctrl+/")) e.ToggleComments();
            if (ImGui::MenuItem("Indent", "Ctrl+]")) e.IndentLines();
            if (ImGui::MenuItem("Outdent", "Ctrl+[")) e.DeindentLines();
            if (ImGui::MenuItem("Move Lines Up", "Alt+Up")) e.MoveUpLines();
            if (ImGui::MenuItem("Move Lines Down", "Alt+Down")) e.MoveDownLines();
            if (ImGui::BeginMenu("Transform")) {
                if (ImGui::MenuItem("Upper Case")) e.SelectionToUpperCase();
                if (ImGui::MenuItem("Lower Case")) e.SelectionToLowerCase();
                if (ImGui::MenuItem("Trim Trailing Whitespace")) e.StripTrailingWhitespaces();
                if (ImGui::MenuItem("Tabs to Spaces")) e.TabsToSpaces();
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Go", cur != nullptr)) {
            if (ImGui::MenuItem("Go to Line...", "Ctrl+G")) st.open_goto = true;
            if (ImGui::MenuItem("Go to Symbol...", "Ctrl+Shift+O", false, cur && cur->luau)) st.open_symbols = true;
            ImGui::Separator();
            if (ImGui::MenuItem("Go to Definition", "F12", false, cur && cur->luau)) go_definition_at_cursor = true;
            kit::tooltip("Jump to where the name under the cursor is declared: in this script, the module a require names, or another project script");
            if (ImGui::MenuItem("Find References", "Shift+F12", false, cur && cur->luau)) st.open_refs = true;
            if (ImGui::MenuItem("Rename Symbol...", "F2", false, cur && cur->luau)) st.open_rename = true;
            kit::tooltip("Rename a local or a global this script defines, everywhere in this script");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View", cur != nullptr)) {
            TextEditor& e = cur->editor;
            bool v = e.IsShowWhitespacesEnabled();
            if (ImGui::MenuItem("Whitespace", nullptr, &v)) e.SetShowWhitespacesEnabled(v);
            v = e.IsWordWrapEnabled();
            if (ImGui::MenuItem("Word Wrap", nullptr, &v)) e.SetWordWrapEnabled(v);
            v = e.IsShowMiniMapEnabled();
            if (ImGui::MenuItem("Minimap", nullptr, &v)) e.SetShowMiniMapEnabled(v);
            ImGui::MenuItem("Problems List", nullptr, &st.show_problems);
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }

    if (st.tabs.empty()) {
        ImGui::Dummy(ImVec2(0, tk::kSpace3));
        ImGui::TextColored(tk::kTextMuted, "No file open. Double-click a script in Assets, choose Edit Script, or:");
        if (kit::icon_text_button("New Script", kit::Icon::Plus, true)) {
            if (auto id = create_script(); id) {
                if (const auto* rec = db_ ? db_->find(*id) : nullptr) (void)edit_in_studio(rec->path);
            } else {
                notify(id.error().message, true);
            }
        }
        ImGui::End();
        return;
    }

    // Keys while this window has focus (Studio's own Ctrl+S saves the scene elsewhere).
    if (script_editor_focused_ && cur) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            if (io.KeyShift) {
                if (auto s = save_all_scripts(); !s) notify(s.error().message, true);
            } else if (auto s = save_script(); !s) {
                notify(s.error().message, true);
            }
        }
        if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_G, false)) st.open_goto = true;
        if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_O, false) && cur->luau) st.open_symbols = true;
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_W, false)) st.confirm_close = cur->key;
        if (cur->luau && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F12, false)) {
            if (io.KeyShift) st.open_refs = true;
            else go_definition_at_cursor = true;
        }
        if (cur->luau && !io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F2, false)) st.open_rename = true;
    }
    if (cur && go_definition_at_cursor) {
        if (const auto at = script_cursor(cur->key); at.first > 0)
            if (auto r = go_to_definition(cur->key, at.first, at.second); !r) notify(r.error().message, true);
    }
    // Find References and Rename are about the symbol under the cursor when they open.
    if (cur && (st.open_refs || st.open_rename)) {
        const auto at = script_cursor(cur->key);
        auto sym = script_symbol_at(cur->key, at.first, at.second);
        if (!sym || sym->scope == script::SymbolScope::None) {
            notify("No name under the cursor", true);
        } else {
            st.nav = std::move(*sym);
            st.nav_line = at.first;
            st.nav_column = at.second;
            st.rename_text = st.nav.name;
            st.rename_error.clear();
            ImGui::OpenPopup(st.open_refs ? "References" : "Rename Symbol");
        }
        st.open_refs = st.open_rename = false;
    }
    if (cur && ImGui::BeginPopup("References")) {
        const char* scope = st.nav.scope == script::SymbolScope::Local    ? "local"
                            : st.nav.scope == script::SymbolScope::Global ? "global"
                                                                          : "member (matched by name)";
        ImGui::TextColored(tk::kTextMuted, "%s, %s: %zu in this script", st.nav.name.c_str(), scope, st.nav.references.size());
        ImGui::Separator();
        for (const script::SourceRange& r : st.nav.references) {
            const std::string text = cur->editor.GetLineText(static_cast<std::size_t>(r.line - 1));
            std::string_view trimmed(text);
            while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.remove_prefix(1);
            const bool def = st.nav.definition && *st.nav.definition == r;
            const std::string row = std::format("{:>5}  {}{}##{}:{}", r.line, def ? "(definition) " : "", trimmed.substr(0, 90), r.line, r.column);
            if (ImGui::Selectable(row.c_str())) {
                (void)set_script_cursor(cur->key, r.line, r.column);
                cur->editor.SetFocus();
            }
        }
        ImGui::EndPopup();
    }
    if (cur && ImGui::BeginPopup("Rename Symbol")) {
        ImGui::Text("Rename '%s' (%zu in this script)", st.nav.name.c_str(), st.nav.references.size());
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##rename", &st.rename_text, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (!st.rename_error.empty()) ImGui::TextColored(tk::kDanger, "%s", st.rename_error.c_str());
        if (enter || ImGui::Button("Rename")) {
            if (auto r = rename_script_symbol(cur->key, st.nav_line, st.nav_column, st.rename_text); !r) {
                st.rename_error = r.error().message;
            } else {
                notify(std::format("Renamed {} to {} ({} place{}); save to apply", st.nav.name, st.rename_text, *r, *r == 1 ? "" : "s"));
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Tabs.
    if (ImGui::BeginTabBar("##scripttabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll |
                                               ImGuiTabBarFlags_AutoSelectNewTabs)) {
        for (std::size_t i = 0; i < st.tabs.size(); ++i) {
            ScriptEditorState::Tab& t = *st.tabs[i];
            st.sync(t);
            bool open = true;
            ImGuiTabItemFlags flags = t.modified ? ImGuiTabItemFlags_UnsavedDocument : 0;
            if (st.select == static_cast<int>(i)) flags |= ImGuiTabItemFlags_SetSelected;
            const std::string label = std::format("{}###{}", fs::Path(t.key).filename().string(), t.key);
            if (ImGui::BeginTabItem(label.c_str(), &open, flags)) {
                st.active = static_cast<int>(i);
                ImGui::EndTabItem();
            }
            if (ImGui::IsItemHovered()) kit::tooltip(t.key.c_str());
            if (!open) st.confirm_close = t.key;
        }
        ImGui::EndTabBar();
    }
    st.select = -1;
    cur = st.active >= 0 && st.active < static_cast<int>(st.tabs.size()) ? st.tabs[static_cast<std::size_t>(st.active)].get() : nullptr;
    if (!cur) {
        ImGui::End();
        return;
    }

    if (cur->disk_changed) {
        ImGui::PushStyleColor(ImGuiCol_Text, tk::kWarning);
        ImGui::TextUnformatted("This file changed on disk while you were editing it.");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::SmallButton("Reload")) (void)revert_script(cur->key);
        ImGui::SameLine();
        if (ImGui::SmallButton("Keep Mine")) cur->disk_changed = false;
    }

    // Re-check the script shortly after typing stops.
    if (cur->analysis_stale && now_seconds() - cur->edited_at > 0.3) st.analyse(*cur);

    const float status_h = ImGui::GetFrameHeightWithSpacing();
    const std::size_t problems = cur->analysis.diagnostics.size();
    const float list_h = st.show_problems && problems > 0 ? std::min(6.0f, static_cast<float>(problems)) * ImGui::GetTextLineHeightWithSpacing() + 8.0f : 0.0f;
    if (cur->focus) {
        cur->editor.SetFocus();
        cur->focus = false;
    }
    {
        // TextEditor lays text out on a fixed glyph grid ("#" width), so it needs a monospace font.
        const kit::MonoFont mono;
        cur->editor.Render("##text", ImVec2(0, -(status_h + list_h)));
    }
    const bool text_hovered = ImGui::IsItemHovered();
    st.sync(*cur);

    // Hover documentation and signature help for engine functions (ADR-1150).
    if (cur->luau) {
        bool hover_shown = false;
        const ImVec2 mouse = ImGui::GetMousePos();
        if (text_hovered && !ImGui::IsAnyMouseDown() && cur->editor.IsMousePosOverGlyph(mouse)) {
            const TextEditor::DocPos at = cur->editor.GetDocPosAtMousePos(mouse);
            if (at.line != st.hover_pos.line || at.index != st.hover_pos.index) {
                st.hover_pos = at;
                st.hover_since = now_seconds();
            } else if (now_seconds() - st.hover_since > 0.45) {
                const std::string text = cur->editor.GetLineText(at.line);
                if (const script::ApiDoc* d = script::api_doc_at(text, static_cast<int>(glyph_to_byte(text, at.index)) + 1)) {
                    if (ImGui::BeginTooltip()) {
                        draw_api_doc(*d);
                        ImGui::EndTooltip();
                    }
                    hover_shown = true;
                }
            }
        } else {
            st.hover_since = now_seconds();
        }
        if (!hover_shown && script_editor_focused_ && !cur->editor.AnyCursorHasSelection()) {
            const auto p = cur->editor.GetMainCursorPosition();
            const std::string text = cur->editor.GetLineText(p.line);
            const script::SignatureHelp h = script::signature_help_at(text, static_cast<int>(glyph_to_byte(text, p.index)) + 1);
            if (h.doc) {
                const ImVec2 caret = cur->editor.DocPos2ScreenPos(p);
                ImGui::SetNextWindowPos(ImVec2(caret.x, caret.y - 2.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
                if (ImGui::BeginTooltip()) {
                    draw_api_doc(*h.doc, h.parameter);
                    ImGui::EndTooltip();
                }
            }
        }
    }

    // Problems of this file.
    if (list_h > 0 && ImGui::BeginChild("##problems", ImVec2(0, list_h), ImGuiChildFlags_Borders)) {
        for (const script::ScriptDiagnostic& d : cur->analysis.diagnostics) {
            const bool err = d.severity == script::DiagnosticSeverity::Error;
            ImGui::PushStyleColor(ImGuiCol_Text, err ? tk::kDanger : tk::kWarning);
            const std::string row = std::format("{}  {}:{}  {}", err ? "error" : "warning", d.line, d.column, d.message);
            if (ImGui::Selectable(row.c_str())) {
                cur->editor.SetCursor(TextEditor::DocPos(static_cast<std::size_t>(d.line - 1), static_cast<std::size_t>(d.column - 1)));
                cur->editor.ScrollToLine(static_cast<std::size_t>(d.line - 1));
                cur->editor.SetFocus();
            }
            ImGui::PopStyleColor();
        }
    }
    if (list_h > 0) ImGui::EndChild();

    // Status bar.
    {
        const auto p = cur->editor.GetMainCursorPosition();
        ImGui::TextColored(tk::kTextMuted, "Ln %d, Col %d   %s   %s", static_cast<int>(p.line) + 1, static_cast<int>(p.index) + 1,
                           cur->editor.GetLanguageName().c_str(), cur->modified ? "modified" : "saved");
        if (cur->luau) {
            ImGui::SameLine();
            const std::size_t e = cur->analysis.error_count(), w = cur->analysis.warning_count();
            if (e) ImGui::TextColored(tk::kDanger, "  %zu error%s", e, e == 1 ? "" : "s");
            else ImGui::TextColored(tk::kTextMuted, "  no errors");
            if (w) {
                ImGui::SameLine();
                ImGui::TextColored(tk::kWarning, " %zu warning%s", w, w == 1 ? "" : "s");
            }
        }
        if (play_state_ != PlayState::Editing) {
            ImGui::SameLine();
            ImGui::TextColored(tk::kAccent, "   Save to hot-reload in the running game");
        }
    }

    // Go to line.
    if (st.open_goto) {
        ImGui::OpenPopup("Go to Line");
        st.open_goto = false;
        st.goto_text.clear();
    }
    if (ImGui::BeginPopup("Go to Line")) {
        ImGui::Text("Line (1-%zu):", cur->editor.GetLineCount());
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ImGui::InputText("##line", &st.goto_text, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsDecimal)) {
            const int line = std::atoi(st.goto_text.c_str());
            if (line > 0) {
                cur->editor.SetCursor(TextEditor::DocPos(static_cast<std::size_t>(line - 1), 0));
                cur->editor.ScrollToLine(static_cast<std::size_t>(line - 1));
                cur->editor.SetFocus();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    // Go to symbol.
    if (st.open_symbols) {
        ImGui::OpenPopup("Go to Symbol");
        st.open_symbols = false;
        st.symbol_filter.clear();
        cur->analysis_stale = true;
        st.analyse(*cur);
    }
    if (ImGui::BeginPopup("Go to Symbol")) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputTextWithHint("##sym", "function or field", &st.symbol_filter, ImGuiInputTextFlags_EnterReturnsTrue);
        int shown = 0;
        for (const script::ScriptSymbol& s : cur->analysis.symbols) {
            if (!st.symbol_filter.empty()) {
                std::string a = s.name, b = st.symbol_filter;
                for (char& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                for (char& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (a.find(b) == std::string::npos) continue;
            }
            const std::string row = std::format("{}{}  :{}", s.function ? "fn " : "   ", s.name, s.line);
            if (ImGui::Selectable(row.c_str()) || (enter && shown == 0)) {
                cur->editor.SetCursor(TextEditor::DocPos(static_cast<std::size_t>(s.line - 1), 0));
                cur->editor.ScrollToLine(static_cast<std::size_t>(s.line - 1));
                cur->editor.SetFocus();
                ImGui::CloseCurrentPopup();
            }
            ++shown;
        }
        if (shown == 0) ImGui::TextDisabled("No matching function or field");
        ImGui::EndPopup();
    }
    // Closing a modified tab.
    if (!st.confirm_close.empty()) {
        if (!script_modified(st.confirm_close)) {
            (void)close_script(st.confirm_close);
            st.confirm_close.clear();
        } else if (!ImGui::IsPopupOpen("Unsaved Script")) {
            ImGui::OpenPopup("Unsaved Script");
        }
    }
    if (ImGui::BeginPopupModal("Unsaved Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Save changes to %s before closing it?", st.confirm_close.c_str());
        if (ImGui::Button("Save", ImVec2(110, 0))) {
            if (auto s = save_script(st.confirm_close); !s) notify(s.error().message, true);
            else (void)close_script(st.confirm_close);
            st.confirm_close.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save", ImVec2(110, 0))) {
            (void)close_script(st.confirm_close, true);
            st.confirm_close.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            st.confirm_close.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// ---- hover documentation and signature help (ADR-1150) ---------------------------------------------

const script::ApiDoc* Editor::script_doc_at(std::string_view file, int line, int column) const {
    if (!script_editor_ || line < 1) return nullptr;
    auto* t = script_editor_->find(file);
    if (!t || !t->luau) return nullptr;
    return script::api_doc_at(t->editor.GetLineText(static_cast<std::size_t>(line - 1)), column);
}

script::SignatureHelp Editor::script_signature_help(std::string_view file) const {
    if (!script_editor_) return {};
    auto* t = script_editor_->find(file);
    if (!t || !t->luau) return {};
    const auto [line, column] = script_cursor(file);
    if (line < 1) return {};
    return script::signature_help_at(t->editor.GetLineText(static_cast<std::size_t>(line - 1)), column);
}

// ---- symbol navigation (ADR-1149) ----------------------------------------------------------------

Status Editor::set_script_cursor(std::string_view file, int line, int column) {
    auto* t = script_editor_state().find(file);
    if (!t) return make_error(ErrorCode::NotFound, std::format("{} is not open in the Script Editor", file));
    const auto l = static_cast<std::size_t>(std::max(line, 1) - 1);
    const std::string text = t->editor.GetLineText(l);
    t->editor.SetCursor(TextEditor::DocPos(l, byte_to_glyph(text, static_cast<std::size_t>(std::max(column, 1) - 1))));
    t->editor.ScrollToLine(l);
    t->focus = true;
    return {};
}

Result<script::SymbolInfo> Editor::script_symbol_at(std::string_view file, int line, int column) const {
    if (!script_editor_) return make_error(ErrorCode::NotFound, "the Script Editor has no open files");
    auto* t = script_editor_->find(file);
    if (!t) return make_error(ErrorCode::NotFound, std::format("{} is not open in the Script Editor", file));
    if (!t->luau) return make_error(ErrorCode::Unsupported, "symbol navigation works in Luau scripts");
    return script::symbol_at(t->editor.GetText(), line, column);
}

Result<std::string> Editor::go_to_definition(std::string_view file, int line, int column) {
    auto sym = script_symbol_at(file, line, column);
    if (!sym) return std::move(sym).error();
    ScriptEditorState::Tab* tab = script_editor_state().find(file);
    // require("./module"): the file next to the script, or under assets/.
    if (!sym->require_path.empty()) {
        std::vector<fs::Path> candidates;
        const fs::Path rel(sym->require_path);
        for (const fs::Path& base : {tab->path.parent_path(), db_ ? db_->assets_dir() : fs::Path{}}) {
            if (base.empty()) continue;
            const fs::Path p = (base / rel).lexically_normal();
            candidates.push_back(p);
            candidates.push_back(fs::Path(p.string() + ".luau"));
            candidates.push_back(fs::Path(p.string() + ".lua"));
            candidates.push_back(p / "init.luau");
        }
        std::error_code ec;
        for (const fs::Path& c : candidates)
            if (sfs::is_regular_file(c, ec)) {
                GAMUT_TRY_STATUS(edit_in_studio(c.string(), 1, 1));
                return active_script();
            }
        return make_error(ErrorCode::NotFound, std::format("no module file for require(\"{}\")", sym->require_path));
    }
    if (sym->scope == script::SymbolScope::None) return make_error(ErrorCode::NotFound, "no name under the cursor");
    if (sym->definition) {
        GAMUT_TRY_STATUS(set_script_cursor(file, sym->definition->line, sym->definition->column));
        return std::string(file);
    }
    // A global or member defined in another project script.
    if (db_ && sym->scope != script::SymbolScope::Local) {
        std::error_code ec;
        std::size_t files = 0;
        for (auto it = sfs::recursive_directory_iterator(db_->assets_dir(), sfs::directory_options::skip_permission_denied, ec);
             it != sfs::recursive_directory_iterator() && files < 4000; it.increment(ec)) {
            if (ec) break;
            const fs::Path& p = it->path();
            if (!it->is_regular_file(ec) || (p.extension() != ".luau" && p.extension() != ".lua")) continue;
            if (sfs::equivalent(p, tab->path, ec)) continue;
            ++files;
            auto text = fs::read_text(p, 4u << 20);
            if (!text) continue;
            for (const script::ScriptSymbol& s : script::analyze_script(*text, {}).symbols) {
                const bool match = sym->scope == script::SymbolScope::Global
                                       ? s.name == sym->name
                                       : s.name.size() > sym->name.size() &&
                                             s.name.ends_with(sym->name) &&
                                             (s.name[s.name.size() - sym->name.size() - 1] == ':' ||
                                              s.name[s.name.size() - sym->name.size() - 1] == '.');
                if (!match) continue;
                GAMUT_TRY_STATUS(edit_in_studio(p.string(), s.line, 1));
                return active_script();
            }
        }
    }
    return make_error(ErrorCode::NotFound, std::format("'{}' is not defined in this project's scripts (an engine API?)", sym->name));
}

Result<std::size_t> Editor::rename_script_symbol(std::string_view file, int line, int column, std::string_view new_name) {
    auto sym = script_symbol_at(file, line, column);
    if (!sym) return std::move(sym).error();
    ScriptEditorState& st = script_editor_state();
    ScriptEditorState::Tab* t = st.find(file);
    auto renamed = script::rename_symbol(t->editor.GetText(), line, column, new_name);
    if (!renamed) return std::move(renamed).error();
    const auto [cursor_line, cursor_column] = script_cursor(file);
    if (*renamed != t->editor.GetText()) {
        t->editor.ReplaceAllText(*renamed); // one undo step
        st.sync(*t);
        t->analysis_stale = true;
    }
    // The caret stays on its line; a longer or shorter name before it shifts it a little.
    (void)set_script_cursor(file, cursor_line, cursor_column);
    return sym->references.size();
}

} // namespace gamut::editor
