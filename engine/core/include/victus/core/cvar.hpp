// SPDX-License-Identifier: Apache-2.0
// Console variables and commands (audit C6, ADR-0512): named, typed settings ("r.quality",
// "game.time_scale") and commands ("play", "stats") that a console line, the command line
// (`+set name value`) or a script can read and change at run time, in the style of Unreal's
// console variables and Quake's cvars.
//
// A Registry is not thread-safe: use it from the main thread (the Studio and the player run
// console lines there). Change callbacks run synchronously inside set().
#pragma once
#include "victus/core/json.hpp"
#include "victus/core/result.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::cvar {

enum class Type : std::uint8_t { Bool, Int, Float, String };
[[nodiscard]] const char* type_name(Type t) noexcept;

enum Flags : std::uint32_t {
    None = 0,
    ReadOnly = 1u << 0, // shown, never set from a console line
    Saved = 1u << 1,    // written by Registry::save_saved() (user settings that persist)
};

class Var {
public:
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::string& help() const noexcept { return help_; }
    [[nodiscard]] Type type() const noexcept { return type_; }
    [[nodiscard]] std::uint32_t flags() const noexcept { return flags_; }
    [[nodiscard]] bool get_bool() const noexcept { return number_ != 0.0; }
    [[nodiscard]] std::int64_t get_int() const noexcept { return static_cast<std::int64_t>(number_); }
    [[nodiscard]] float get_float() const noexcept { return static_cast<float>(number_); }
    [[nodiscard]] double get_number() const noexcept { return number_; }
    [[nodiscard]] const std::string& get_string() const noexcept { return text_; }
    // The value as a console line shows it ("true", "3", "0.5", "high").
    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] std::string default_string() const;
    [[nodiscard]] bool is_default() const noexcept { return number_ == default_number_ && text_ == default_text_; }
    // Allowed words for a String var (empty: anything); min/max for numbers.
    [[nodiscard]] const std::vector<std::string>& choices() const noexcept { return choices_; }
    [[nodiscard]] double min() const noexcept { return min_; }
    [[nodiscard]] double max() const noexcept { return max_; }

private:
    friend class Registry;
    std::string name_, help_;
    Type type_{Type::Bool};
    std::uint32_t flags_{0};
    double number_{0}, default_number_{0}, min_{-1e300}, max_{1e300};
    std::string text_, default_text_;
    std::vector<std::string> choices_;
    std::vector<std::function<void(const Var&)>> on_change_;
};

// A command's arguments (after its name) and where it writes its reply.
using Command = std::function<Result<std::string>(std::span<const std::string> args)>;

class Registry {
public:
    // Registering a name twice returns the existing var (its type must match, else InvalidArgument).
    Result<Var*> add_bool(std::string name, bool value, std::string help, std::uint32_t flags = None);
    Result<Var*> add_int(std::string name, std::int64_t value, std::string help, std::int64_t min, std::int64_t max,
                         std::uint32_t flags = None);
    Result<Var*> add_float(std::string name, double value, std::string help, double min, double max,
                           std::uint32_t flags = None);
    Result<Var*> add_string(std::string name, std::string value, std::string help, std::vector<std::string> choices = {},
                            std::uint32_t flags = None);
    Status add_command(std::string name, std::string help, Command fn);
    void remove(std::string_view name); // a var or a command

    [[nodiscard]] Var* find(std::string_view name);
    [[nodiscard]] const Var* find(std::string_view name) const;
    [[nodiscard]] bool has_command(std::string_view name) const;
    // Called after every change of `name` (also by reset); returns false if there is no such var.
    bool on_change(std::string_view name, std::function<void(const Var&)> fn);

    // Parses `text` for the var's type ("1/0/true/false/on/off", numbers, a listed word) and
    // clamps numbers into range. ReadOnly vars refuse unless `force` (code may still change them).
    Status set(std::string_view name, std::string_view text, bool force = false);
    Status reset(std::string_view name);

    // One console line: "name" shows a var, "name value" sets it, "command args..." runs one.
    // Built in: help [prefix], find <text>, reset <name>, toggle <bool var>. Arguments split on
    // spaces; "double quotes" keep spaces. Several commands may be joined with ';'.
    Result<std::string> execute(std::string_view line);

    // Names (vars, commands and built-ins) starting with `prefix`, sorted.
    [[nodiscard]] std::vector<std::string> complete(std::string_view prefix) const;
    // Every var and command name, sorted, with its one-line help.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> list() const;

    // Saved vars that differ from their defaults, as {"name": "value"}; load() sets each known
    // one and skips (and reports) unknown or invalid entries.
    [[nodiscard]] json::Value save_saved() const;
    std::vector<std::string> load(const json::Value& values);

    // "+set name value" triples from a command line, applied in order; other arguments are skipped.
    // Names nobody has registered yet are kept and applied when an add_* registers them (a game
    // script declaring its tunable after launch); pending() lists those still waiting.
    std::vector<std::string> apply_args(std::span<const std::string> args);
    [[nodiscard]] std::vector<std::string> pending() const;

private:
    Result<Var*> add(std::string name, Type type, std::string help, std::uint32_t flags);
    Result<std::string> run_one(std::span<const std::string> words);
    void apply_pending(Var& v);
    std::map<std::string, std::string, std::less<>> pending_;
    std::map<std::string, std::unique_ptr<Var>, std::less<>> vars_;
    struct Cmd {
        std::string help;
        Command fn;
    };
    std::map<std::string, Cmd, std::less<>> commands_;
};

// Splits a console line into words (spaces separate, "double quotes" group, \" escapes).
[[nodiscard]] std::vector<std::string> split_words(std::string_view line);

// The process-wide registry the engine's own variables live in.
[[nodiscard]] Registry& global();

} // namespace victus::cvar
