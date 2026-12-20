// SPDX-License-Identifier: Apache-2.0
// Fallback to fonts installed on the device (ADR-0498).
#include "victus/text/text.hpp"

#include "victus/core/log.hpp"

#include <hb-ot.h>
#include <hb.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace victus::text {

namespace {

namespace stdfs = std::filesystem;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool font_extension(const stdfs::path& p) {
    const std::string e = lower(p.extension().string());
    return e == ".ttf" || e == ".otf" || e == ".ttc" || e == ".otc";
}

const char* env(const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? v : nullptr;
}

// File-name hints per script: names containing one of these are tried first for that script.
// Covers the families operating systems ship (Noto on Android/Linux, Windows and macOS fonts).
std::vector<const char*> script_hints(hb_script_t script) {
    switch (script) {
    case HB_SCRIPT_HAN:
    case HB_SCRIPT_HIRAGANA:
    case HB_SCRIPT_KATAKANA:
    case HB_SCRIPT_BOPOMOFO:
    case HB_SCRIPT_HANGUL:
        return {"cjk", "droidsansfallback", "notosanssc", "notosanstc", "notosansjp", "notosanskr", "notosanshk", "sourcehan",
                "wqy", "msyh", "msjh", "yugoth", "meiryo", "msgothic", "malgun", "simsun", "simhei", "pingfang", "hiragino",
                "applesdgothic", "stheiti", "applegothic", "arialuni", "unifont"};
    case HB_SCRIPT_THAI: return {"thai", "tahoma", "leelawad", "thonburi"};
    case HB_SCRIPT_LAO: return {"lao"};
    case HB_SCRIPT_KHMER: return {"khmer"};
    case HB_SCRIPT_MYANMAR: return {"myanmar"};
    case HB_SCRIPT_DEVANAGARI: return {"devanagari", "mangal", "nirmala", "kohinoor"};
    case HB_SCRIPT_BENGALI: return {"bengali", "bangla", "vrinda", "nirmala"};
    case HB_SCRIPT_GURMUKHI: return {"gurmukhi", "raavi", "nirmala"};
    case HB_SCRIPT_GUJARATI: return {"gujarati", "shruti", "nirmala"};
    case HB_SCRIPT_ORIYA: return {"oriya", "kalinga", "nirmala"};
    case HB_SCRIPT_TAMIL: return {"tamil", "latha", "nirmala"};
    case HB_SCRIPT_TELUGU: return {"telugu", "gautami", "nirmala"};
    case HB_SCRIPT_KANNADA: return {"kannada", "tunga", "nirmala"};
    case HB_SCRIPT_MALAYALAM: return {"malayalam", "kartika", "nirmala"};
    case HB_SCRIPT_SINHALA: return {"sinhala", "iskoola", "nirmala"};
    case HB_SCRIPT_TIBETAN: return {"tibetan", "himalaya"};
    case HB_SCRIPT_HEBREW: return {"hebrew", "arial", "david"};
    case HB_SCRIPT_ARABIC: return {"arabic", "naskh", "kufi", "segoeui", "arial", "tahoma"};
    case HB_SCRIPT_SYRIAC: return {"syriac"};
    case HB_SCRIPT_THAANA: return {"thaana", "mvboli"};
    case HB_SCRIPT_ARMENIAN: return {"armenian"};
    case HB_SCRIPT_GEORGIAN: return {"georgian", "sylfaen"};
    case HB_SCRIPT_ETHIOPIC: return {"ethiopic", "nyala", "ebrima"};
    case HB_SCRIPT_CHEROKEE: return {"cherokee", "gadugi"};
    case HB_SCRIPT_MONGOLIAN: return {"mongolian", "baiti"};
    case HB_SCRIPT_YI: return {"yi", "msyi"};
    default: return {};
    }
}

// Families with wide coverage, tried after script hints and before the rest.
constexpr const char* kCommon[] = {"noto", "droid", "dejavu", "roboto", "segoe", "arial", "liberation", "freesans", "helvetica",
                                   "symbol", "unifont"};

struct Face {
    std::string path;
    unsigned index{0};
    std::string key;           // lower-case file name, for hints
    hb_set_t* coverage{nullptr}; // null until probed
    bool probed{false};
    bool usable{false};        // has outlines and parsed
    std::shared_ptr<Font> font; // loaded when it served a lookup
};

bool has_table(hb_face_t* face, hb_tag_t tag) {
    hb_blob_t* b = hb_face_reference_table(face, tag);
    const bool has = hb_blob_get_length(b) > 0;
    hb_blob_destroy(b);
    return has;
}

} // namespace

struct SystemFonts::Impl {
    SystemFontOptions options;
    mutable std::mutex mutex;
    bool indexed{false};
    std::vector<Face> faces;
    std::unordered_set<char32_t> misses; // code points no face covers (every face probed)
    SystemFontStats stats;

    ~Impl() {
        for (Face& f : faces)
            if (f.coverage) hb_set_destroy(f.coverage);
    }

    void index() {
        indexed = true;
        std::vector<std::string> dirs = options.directories.empty() ? default_directories() : options.directories;
        std::vector<std::string> files;
        for (const std::string& d : dirs) {
            std::error_code ec;
            if (!stdfs::is_directory(d, ec)) continue;
            stdfs::recursive_directory_iterator it(d, stdfs::directory_options::skip_permission_denied, ec), end;
            for (; !ec && it != end && files.size() < options.max_files; it.increment(ec)) {
                if (it.depth() > 6) {
                    it.disable_recursion_pending();
                    continue;
                }
                std::error_code fec;
                if (it->is_regular_file(fec) && font_extension(it->path())) files.push_back(it->path().string());
            }
        }
        std::sort(files.begin(), files.end());
        files.erase(std::unique(files.begin(), files.end()), files.end());
        for (const std::string& path : files) {
            Face f;
            f.path = path;
            f.key = lower(stdfs::path(path).filename().string());
            // Collections list their faces when first probed (see probe); index 0 stands for the file.
            faces.push_back(std::move(f));
        }
        stats.files = files.size();
        VICTUS_LOG_DEBUG("text", "system fonts: {} files in {} folders", files.size(), dirs.size());
    }

    // Reads coverage of faces[i] (and appends the other faces of a collection the first time).
    void probe(std::size_t i) {
        Face& f = faces[i];
        if (f.probed) return;
        f.probed = true;
        hb_blob_t* blob = hb_blob_create_from_file_or_fail(f.path.c_str());
        if (!blob) return;
        const unsigned count = hb_face_count(blob);
        if (f.index == 0 && count > 1 && faces.size() < options.max_files * 4) {
            for (unsigned k = 1; k < count && k < 64; ++k) {
                Face more;
                more.path = f.path;
                more.index = k;
                more.key = f.key;
                faces.push_back(std::move(more));
            }
        }
        Face& g = faces[i]; // push_back may have moved it
        if (g.index < count) {
            hb_face_t* face = hb_face_create(blob, g.index);
            const bool outlines = has_table(face, HB_TAG('g', 'l', 'y', 'f')) || has_table(face, HB_TAG('C', 'F', 'F', ' ')) ||
                                  has_table(face, HB_TAG('C', 'F', 'F', '2'));
            if (outlines || !options.skip_color_bitmap_fonts) {
                g.coverage = hb_set_create();
                hb_face_collect_unicodes(face, g.coverage);
                g.usable = hb_set_get_population(g.coverage) > 0;
            }
            hb_face_destroy(face);
            ++stats.probed;
        }
        hb_blob_destroy(blob);
    }

    int rank(const Face& f, const std::vector<const char*>& hints) const {
        for (const char* h : hints)
            if (f.key.find(h) != std::string::npos) return 0;
        for (const char* h : kCommon)
            if (f.key.find(h) != std::string::npos) return 1;
        return 2;
    }

    // Regular weights first within a rank, so fallback text does not come out bold or thin.
    static int weight_penalty(const std::string& key) {
        for (const char* w : {"bold", "black", "heavy", "thin", "light", "italic", "oblique", "condensed", "mono"})
            if (key.find(w) != std::string::npos) return 1;
        return 0;
    }

    std::shared_ptr<Font> load(Face& f) {
        if (f.font) return f.font;
        std::size_t loaded = 0;
        for (const Face& o : faces) loaded += o.font ? 1 : 0;
        if (loaded >= options.max_loaded_faces) {
            VICTUS_LOG_WARN("text", "system fonts: {} faces already loaded; not loading '{}'", loaded, f.path);
            return nullptr;
        }
        auto font = Font::create_from_file(f.path, f.index);
        if (!font) {
            VICTUS_LOG_WARN("text", "system font '{}': {}", f.path, font.error().message);
            f.usable = false;
            return nullptr;
        }
        f.font = std::move(font).value();
        ++stats.loaded;
        VICTUS_LOG_INFO("text", "system font fallback: {}", f.font->name());
        return f.font;
    }

    std::shared_ptr<Font> find(char32_t cp) {
        ++stats.lookups;
        if (!indexed) index();
        if (misses.contains(cp)) return nullptr;
        // Faces already loaded first (no new memory), then ranked candidates.
        for (Face& f : faces)
            if (f.font && f.coverage && hb_set_has(f.coverage, cp)) return f.font;
        const auto hints = script_hints(hb_unicode_script(hb_unicode_funcs_get_default(), cp));
        for (int pass = 0; pass < 2; ++pass) {
            // Pass 0 covers faces known so far; probing collections can add faces, so pass 1
            // catches the extra faces of collections probed in pass 0.
            std::vector<std::size_t> order(faces.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                const int ra = rank(faces[a], hints), rb = rank(faces[b], hints);
                if (ra != rb) return ra < rb;
                const int wa = weight_penalty(faces[a].key), wb = weight_penalty(faces[b].key);
                if (wa != wb) return wa < wb;
                return faces[a].index < faces[b].index;
            });
            for (const std::size_t i : order) {
                probe(i);
                Face& f = faces[i];
                if (f.usable && f.coverage && hb_set_has(f.coverage, cp)) {
                    if (auto font = load(f); font && font->has_glyph(cp)) return font;
                }
            }
            bool all = true;
            for (const Face& f : faces) all = all && f.probed;
            if (all) break;
        }
        ++stats.misses;
        if (misses.size() < 65536) misses.insert(cp);
        return nullptr;
    }
};

SystemFonts::SystemFonts(SystemFontOptions options) : impl_(std::make_unique<Impl>()) { impl_->options = std::move(options); }
SystemFonts::~SystemFonts() = default;

std::shared_ptr<Font> SystemFonts::face_for(char32_t cp) {
    std::lock_guard lock(impl_->mutex);
    return impl_->find(cp);
}

SystemFontStats SystemFonts::stats() const {
    std::lock_guard lock(impl_->mutex);
    SystemFontStats s = impl_->stats;
    s.loaded = 0;
    for (const Face& f : impl_->faces) s.loaded += f.font ? 1 : 0;
    return s;
}

std::vector<std::string> SystemFonts::default_directories() {
    std::vector<std::string> dirs;
#if defined(_WIN32)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    if (const char* list = env("VICTUS_SYSTEM_FONT_DIRS")) {
        std::string s(list);
        std::size_t b = 0;
        while (b <= s.size()) {
            const std::size_t e = s.find(sep, b);
            const std::string d = s.substr(b, e == std::string::npos ? std::string::npos : e - b);
            if (!d.empty()) dirs.push_back(d);
            if (e == std::string::npos) break;
            b = e + 1;
        }
        return dirs;
    }
#if defined(_WIN32)
    if (const char* w = env("WINDIR")) dirs.push_back(std::string(w) + "\\Fonts");
    else dirs.emplace_back("C:\\Windows\\Fonts");
    if (const char* l = env("LOCALAPPDATA")) dirs.push_back(std::string(l) + "\\Microsoft\\Windows\\Fonts");
#elif defined(__ANDROID__)
    dirs = {"/system/fonts", "/product/fonts", "/system/product/fonts"};
#elif defined(__APPLE__)
    dirs = {"/System/Library/Fonts", "/System/Library/Fonts/Supplemental", "/Library/Fonts"};
    if (const char* h = env("HOME")) dirs.push_back(std::string(h) + "/Library/Fonts");
#else
    dirs = {"/usr/share/fonts", "/usr/local/share/fonts"};
    if (const char* x = env("XDG_DATA_HOME")) dirs.push_back(std::string(x) + "/fonts");
    if (const char* h = env("HOME")) {
        dirs.push_back(std::string(h) + "/.local/share/fonts");
        dirs.push_back(std::string(h) + "/.fonts");
    }
#endif
    return dirs;
}

std::shared_ptr<SystemFonts> SystemFonts::shared() {
    if (const char* v = env("VICTUS_SYSTEM_FONTS"); v && std::string_view(v) == "0") return nullptr;
    static const std::shared_ptr<SystemFonts> instance = std::make_shared<SystemFonts>();
    return instance;
}

} // namespace victus::text
