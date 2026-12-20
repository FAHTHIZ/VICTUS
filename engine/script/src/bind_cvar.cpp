// SPDX-License-Identifier: Apache-2.0
// cvar.* (ADR-0513): console variables from scripts. A game reads and changes the engine's
// variables (r.quality, game.time_scale) and declares its own tunables (g.enemy_speed) that
// `+set` on the player command line and the console then reach.
#include "script_internal.hpp"
#include "victus/core/cvar.hpp"

namespace victus::script::detail {
namespace {

cvar::Registry& registry_of(lua_State* L) {
    auto* r = host_of(L).options.cvars;
    return r ? *r : cvar::global();
}

void push_value(lua_State* L, const cvar::Var& v) {
    switch (v.type()) {
    case cvar::Type::Bool: lua_pushboolean(L, v.get_bool()); break;
    case cvar::Type::Int:
    case cvar::Type::Float: lua_pushnumber(L, v.get_number()); break;
    case cvar::Type::String: lua_pushlstring(L, v.get_string().data(), v.get_string().size()); break;
    }
}

// The text Registry::set parses for a Luau value (booleans, numbers or strings).
std::string text_of(lua_State* L, int index) {
    switch (lua_type(L, index)) {
    case LUA_TBOOLEAN: return lua_toboolean(L, index) ? "true" : "false";
    case LUA_TNUMBER: {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.17g", lua_tonumber(L, index));
        return buf;
    }
    case LUA_TSTRING: return lua_tostring(L, index);
    default: luaL_error(L, "cvar value must be a boolean, number or string"); return {};
    }
}

int fail(lua_State* L, const std::string& message) {
    lua_pushnil(L);
    lua_pushlstring(L, message.data(), message.size());
    return 2;
}

double number_field(lua_State* L, int table, const char* name, double fallback) {
    lua_getfield(L, table, name);
    const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : fallback;
    lua_pop(L, 1);
    return v;
}

} // namespace

// cvar.get(name) -> boolean | number | string | nil: the value, typed; nil for unknown names.
int cvar_get(lua_State* L) {
    const auto* v = registry_of(L).find(luaL_checkstring(L, 1));
    if (!v) {
        lua_pushnil(L);
        return 1;
    }
    push_value(L, *v);
    return 1;
}

// cvar.set(name, value) -> true | nil, message: parsed and clamped like a console line.
// Read-only variables refuse.
int cvar_set(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const std::string text = text_of(L, 2);
    if (auto st = registry_of(L).set(name, text); !st) return fail(L, st.error().message);
    lua_pushboolean(L, 1);
    return 1;
}

// cvar.add(name, default, help?, options?) -> value | nil, message: declares a game variable
// whose type follows `default` (boolean, number or string). options = {min=, max=,
// choices={...}, saved=bool}. Declaring an existing name returns its current value (so a
// `+set` given before the script ran wins).
int cvar_add(lua_State* L) {
    std::string name = luaL_checkstring(L, 1);
    const char* help = luaL_optstring(L, 3, "");
    const bool has_opts = lua_istable(L, 4);
    std::uint32_t flags = cvar::None;
    if (has_opts) {
        lua_getfield(L, 4, "saved");
        if (lua_toboolean(L, -1)) flags |= cvar::Saved;
        lua_pop(L, 1);
    }
    auto& reg = registry_of(L);
    Result<cvar::Var*> r = make_error(ErrorCode::InvalidArgument, "cvar default must be a boolean, number or string");
    switch (lua_type(L, 2)) {
    case LUA_TBOOLEAN: r = reg.add_bool(name, lua_toboolean(L, 2) != 0, help, flags); break;
    case LUA_TNUMBER: {
        const double lo = has_opts ? number_field(L, 4, "min", -1e300) : -1e300;
        const double hi = has_opts ? number_field(L, 4, "max", 1e300) : 1e300;
        r = reg.add_float(name, lua_tonumber(L, 2), help, lo, hi, flags);
        break;
    }
    case LUA_TSTRING: {
        std::vector<std::string> choices;
        if (has_opts) {
            lua_getfield(L, 4, "choices");
            if (lua_istable(L, -1)) {
                const int n = lua_objlen(L, -1);
                for (int i = 1; i <= n; ++i) {
                    lua_rawgeti(L, -1, i);
                    if (lua_isstring(L, -1)) choices.emplace_back(lua_tostring(L, -1));
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
        r = reg.add_string(name, lua_tostring(L, 2), help, std::move(choices), flags);
        break;
    }
    default: break;
    }
    if (!r) return fail(L, r.error().message);
    push_value(L, **r);
    return 1;
}

// cvar.exec(line) -> text | nil, message: runs a console line ("r.quality low; game.time_scale").
int cvar_exec(lua_State* L) {
    auto r = registry_of(L).execute(luaL_checkstring(L, 1));
    if (!r) return fail(L, r.error().message);
    lua_pushlstring(L, r->data(), r->size());
    return 1;
}

// cvar.list(prefix?) -> {{name=, help=, value=?}, ...}: variables and commands, sorted;
// commands have no value.
int cvar_list(lua_State* L) {
    const std::string prefix = luaL_optstring(L, 1, "");
    auto& reg = registry_of(L);
    lua_newtable(L);
    int i = 0;
    for (const auto& [name, help] : reg.list()) {
        if (name.compare(0, prefix.size(), prefix) != 0) continue;
        lua_newtable(L);
        lua_pushlstring(L, name.data(), name.size());
        lua_setfield(L, -2, "name");
        lua_pushlstring(L, help.data(), help.size());
        lua_setfield(L, -2, "help");
        if (const auto* v = reg.find(name)) {
            push_value(L, *v);
            lua_setfield(L, -2, "value");
        }
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

} // namespace victus::script::detail
