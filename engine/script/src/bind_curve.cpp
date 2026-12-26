// SPDX-License-Identifier: Apache-2.0
// curve.* (ADR-1158): sample the project's curve assets (`.vcurve`) by time. Curves are read on
// first use and again when their file changes, so edits in the Curve Editor show up while the
// game runs.
#include "script_internal.hpp"

namespace gamut::script::detail {
namespace {

constexpr std::size_t kMaxCurveBytes = 8u << 20;

// "curves/falloff" and "curves/falloff.vcurve" name the same curve.
std::string curve_path(std::string_view path) {
    std::string p(path);
    if (!p.ends_with(gameplay::kCurveExtension)) p += gameplay::kCurveExtension;
    return p;
}

// The curve at argument 1; raises a Luau error naming the file when it is missing or invalid.
const gameplay::Curve& curve_arg(lua_State* L) {
    auto& h = host_of(L);
    const std::string path = curve_path(luaL_checkstring(L, 1));
    std::string error;
    // Already looked at this frame (ADR-1203): no path resolution or file time check.
    if (auto it = h.curves.find(path); it != h.curves.end() && it->second.curve && it->second.checked == h.asset_epoch)
        return *it->second.curve;
    {
        auto file = fs::resolve_under(h.options.assets_root, path);
        if (!file) {
            error = std::format("curve: '{}': {}", path, file.error().message);
        } else {
            std::error_code ec;
            const auto mtime = sfs::last_write_time(*file, ec);
            auto& entry = h.curves[path];
            if (!entry.curve || ec || mtime != entry.mtime) {
                auto text = fs::read_text(*file, kMaxCurveBytes);
                auto parsed = text ? gameplay::parse_curve(*text, path) : Result<gameplay::Curve>(std::move(text).error());
                if (parsed) {
                    entry.curve = std::make_shared<const gameplay::Curve>(std::move(*parsed));
                    entry.mtime = mtime;
                } else {
                    error = parsed.error().message.starts_with(path) ? "curve: " + parsed.error().message
                                                                     : std::format("curve: '{}': {}", path, parsed.error().message);
                    h.curves.erase(path);
                }
            }
            if (error.empty()) {
                auto& kept = h.curves[path];
                kept.checked = h.asset_epoch;
                return *kept.curve;
            }
        }
    }
    // luaL_error is declared noreturn (l_noret) for every compiler, so nothing may follow it:
    // MSVC rejects a fallback return as unreachable code (C4702).
    luaL_error(L, "%s", error.c_str());
}

// The channel named or numbered (1-based) at argument `arg`; the first channel when absent.
const gameplay::CurveChannel& channel_arg(lua_State* L, const gameplay::Curve& c, int arg) {
    std::size_t i = 0;
    if (lua_type(L, arg) == LUA_TSTRING) {
        i = c.channel(lua_tostring(L, arg));
        if (i == gameplay::Curve::npos) luaL_error(L, "curve: '%s' has no channel '%s'", lua_tostring(L, 1), lua_tostring(L, arg));
    } else if (!lua_isnoneornil(L, arg)) {
        const lua_Integer n = luaL_checkinteger(L, arg);
        if (n < 1 || static_cast<std::size_t>(n) > c.channels.size())
            luaL_error(L, "curve: '%s' has %d channel(s), not %d", lua_tostring(L, 1), static_cast<int>(c.channels.size()), static_cast<int>(n));
        i = static_cast<std::size_t>(n - 1);
    }
    return c.channels[i];
}

} // namespace

// curve.eval(path, time [, channel]) -> number: the channel (name or 1-based index; the first by
// default) at `time`, with the curve's pre/post wrapping.
int curve_eval(lua_State* L) {
    const gameplay::Curve& c = curve_arg(L);
    const auto t = static_cast<float>(luaL_checknumber(L, 2));
    lua_pushnumber(L, channel_arg(L, c, 3).evaluate(t));
    return 1;
}

// curve.sample(path, time) -> {channel = number}: every channel at `time`.
int curve_sample(lua_State* L) {
    const gameplay::Curve& c = curve_arg(L);
    const auto t = static_cast<float>(luaL_checknumber(L, 2));
    lua_createtable(L, 0, static_cast<int>(c.channels.size()));
    for (const auto& ch : c.channels) {
        lua_pushnumber(L, ch.evaluate(t));
        lua_setfield(L, -2, ch.name.c_str());
    }
    return 1;
}

// curve.range(path) -> first, last | nil: the earliest and latest key time over all channels.
int curve_range(lua_State* L) {
    const gameplay::Curve& c = curve_arg(L);
    const auto r = c.range();
    if (!r) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushnumber(L, r->first);
    lua_pushnumber(L, r->second);
    return 2;
}

// curve.channels(path) -> {string}: the channel names, in file order.
int curve_channels(lua_State* L) {
    const gameplay::Curve& c = curve_arg(L);
    lua_createtable(L, static_cast<int>(c.channels.size()), 0);
    for (std::size_t i = 0; i < c.channels.size(); ++i) {
        lua_pushstring(L, c.channels[i].name.c_str());
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

} // namespace gamut::script::detail
