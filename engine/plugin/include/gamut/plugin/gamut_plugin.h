/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Gamut native plugin SDK: the stable C ABI between the engine and a plugin library.
 *
 * A plugin is a shared library (.so / .dll / .dylib) plus a JSON manifest (`<name>.vplugin`) in
 * the project's `plugins/<name>/` directory. The library exports one function,
 * `gamut_plugin_entry` (or the manifest's "entry"), which the host calls once after loading:
 *
 *     GAMUT_PLUGIN_EXPORT int gamut_plugin_entry(const GamutHostApi* host, GamutPluginDesc* out);
 *
 * The entry fills `out` (callbacks and the API version the plugin was compiled against) and
 * returns GAMUT_PLUGIN_OK. Engine services are requested by name through
 * host->get_interface("gamut.log.1"); each name identifies a frozen struct layout. Compatibility
 * rules (docs/PLUGINS.md, ADR-0078):
 *   - GAMUT_PLUGIN_API_MAJOR changes only for breaking changes; the host loads a plugin only
 *     when the majors match and the plugin's minor is <= the host's minor.
 *   - A minor bump only adds interfaces. A published interface struct never changes: new or
 *     changed functions ship as a new name ("gamut.scene.2") and the old one stays served.
 *   - Every struct starts with `struct_size` so the host can tell which fields a plugin knows.
 *
 * Threading: every host function and plugin callback runs on the simulation thread. Strings
 * passed to the plugin are valid only for the duration of the call. Plugins must not throw C++
 * exceptions or longjmp across this boundary.
 */
#ifndef GAMUT_PLUGIN_H
#define GAMUT_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GAMUT_PLUGIN_API_MAJOR 1
#define GAMUT_PLUGIN_API_MINOR 3

#if defined(_WIN32)
#define GAMUT_PLUGIN_EXPORT __declspec(dllexport)
#else
#define GAMUT_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#define GAMUT_PLUGIN_OK 0
#define GAMUT_PLUGIN_ERROR 1

/* Opaque handles owned by the host. */
typedef struct GamutHost GamutHost;   /* one per loaded plugin; identifies the caller */
typedef struct GamutScene GamutScene; /* the running scene, valid during a system callback */
typedef struct GamutUi GamutUi;       /* Studio widgets, valid during a panel or inspector callback (API 1.3) */
typedef struct GamutDraw GamutDraw;   /* viewport lines, valid during a gizmo callback (API 1.3) */

/* Entity handles are generation-checked 64-bit values; 0 is never a live entity. */
typedef uint64_t GamutEntity;
#define GAMUT_NULL_ENTITY ((GamutEntity)0)

typedef struct GamutHostApi {
    uint32_t struct_size;
    uint32_t api_major;
    uint32_t api_minor;
    GamutHost* host;
    /* Returns the interface struct for `name` (e.g. "gamut.log.1") or NULL when unknown. */
    const void* (*get_interface)(GamutHost* host, const char* name);
    /* Records the reason for a failing init; shown in diagnostics and `gamut plugins`. */
    void (*set_error)(GamutHost* host, const char* message);
} GamutHostApi;

typedef struct GamutPluginDesc {
    uint32_t struct_size;  /* sizeof(GamutPluginDesc) as compiled by the plugin */
    uint32_t api_major;    /* GAMUT_PLUGIN_API_MAJOR as compiled by the plugin */
    uint32_t api_minor;    /* GAMUT_PLUGIN_API_MINOR as compiled by the plugin */
    void* user;            /* passed back to every callback */
    /* Called once, in dependency order, after every dependency initialized. Register systems
     * and functions here. Return GAMUT_PLUGIN_OK; anything else fails the plugin (and skips
     * the plugins that depend on it). May be NULL. */
    int (*init)(void* user);
    /* Called once, in reverse init order, only when init succeeded. May be NULL. */
    void (*shutdown)(void* user);
} GamutPluginDesc;

typedef int (*GamutPluginEntryFn)(const GamutHostApi* host, GamutPluginDesc* out);

/* ---- "gamut.log.1" -------------------------------------------------------------------- */
#define GAMUT_LOG_INTERFACE_1 "gamut.log.1"
enum { GAMUT_LOG_DEBUG = 1, GAMUT_LOG_INFO = 2, GAMUT_LOG_WARN = 3, GAMUT_LOG_ERROR = 4 };
typedef struct GamutLogV1 {
    uint32_t struct_size;
    /* Writes to the engine log under the category "plugin.<name>". */
    void (*write)(GamutHost* host, int level, const char* message);
} GamutLogV1;

/* ---- "gamut.systems.1" ---------------------------------------------------------------- */
#define GAMUT_SYSTEMS_INTERFACE_1 "gamut.systems.1"
/* Simulation phases, in run order each frame (fixed update runs 0..n times at the fixed step). */
enum {
    GAMUT_PHASE_PRE_UPDATE = 0,
    GAMUT_PHASE_FIXED_UPDATE = 1,
    GAMUT_PHASE_UPDATE = 2,
    GAMUT_PHASE_POST_UPDATE = 3
};
typedef void (*GamutSystemFn)(void* user, GamutScene* scene, float dt);
typedef struct GamutSystemsV1 {
    uint32_t struct_size;
    /* Registers a per-frame system named "plugin.<plugin>.<name>". Only valid during init.
     * Returns GAMUT_PLUGIN_OK, or GAMUT_PLUGIN_ERROR for a bad phase/name or a call after init. */
    int (*add_system)(GamutHost* host, const char* name, int phase, GamutSystemFn fn, void* user);
} GamutSystemsV1;

/* ---- "gamut.systems.2" (API 1.2) ------------------------------------------------------- */
/* Systems with scheduling options: ordering, intervals and parallel batches (ADR-0708, the
 * engine's ADR-0305 rules). Lists are comma-separated, spaces ignored; NULL or "" means none. */
#define GAMUT_SYSTEMS_INTERFACE_2 "gamut.systems.2"
typedef struct GamutSystemOptions {
    uint32_t struct_size; /* sizeof(GamutSystemOptions) */
    /* 1: the system may run on a worker thread beside other parallel systems of its phase
     * whose access does not conflict. It must then be thread-safe, touch only what `reads` and
     * `writes` name (component names such as "Transform", or any shared key; "*" = all), and
     * make no structural change: gamut.scene.1 create/destroy fail inside it (create returns
     * GAMUT_NULL_ENTITY). Getters and the transform setters are fine. */
    int parallel;
    const char* reads;  /* e.g. "Transform,Name" */
    const char* writes; /* e.g. "Transform" */
    const char* after;  /* full system names, e.g. "plugin.other.tick,rotator" */
    const char* before;
    uint32_t interval; /* run every Nth pass of the phase with the summed dt; 0 or 1 = every */
    uint32_t offset;   /* 0..interval-1, staggers systems sharing an interval */
} GamutSystemOptions;
typedef struct GamutSystemsV2 {
    uint32_t struct_size;
    /* As gamut.systems.1 add_system, with options (NULL = the defaults: serial, every pass).
     * Returns GAMUT_PLUGIN_ERROR also for a bad option (offset >= interval, too-small struct). */
    int (*add_system)(GamutHost* host, const char* name, int phase, GamutSystemFn fn, void* user,
                      const GamutSystemOptions* options);
} GamutSystemsV2;

/* ---- "gamut.scene.1" ------------------------------------------------------------------ */
#define GAMUT_SCENE_INTERFACE_1 "gamut.scene.1"
typedef struct GamutSceneV1 {
    uint32_t struct_size;
    /* First entity with this exact name, or GAMUT_NULL_ENTITY. */
    GamutEntity (*find_by_name)(GamutScene* scene, const char* name);
    /* Creates an entity (with Transform) under `parent` (GAMUT_NULL_ENTITY for the root). */
    GamutEntity (*create)(GamutScene* scene, const char* name, GamutEntity parent);
    /* Destroys the entity and its subtree; ignores dead handles. */
    void (*destroy)(GamutScene* scene, GamutEntity entity);
    int (*alive)(GamutScene* scene, GamutEntity entity);
    size_t (*entity_count)(GamutScene* scene);
    /* Copies the name (NUL-terminated, truncated to cap) and returns its full length. */
    size_t (*get_name)(GamutScene* scene, GamutEntity entity, char* buffer, size_t cap);
    /* Local transform. Getters return GAMUT_PLUGIN_ERROR for a dead entity. */
    int (*get_position)(GamutScene* scene, GamutEntity entity, float out_xyz[3]);
    int (*set_position)(GamutScene* scene, GamutEntity entity, const float xyz[3]);
    int (*get_rotation)(GamutScene* scene, GamutEntity entity, float out_xyzw[4]);
    int (*set_rotation)(GamutScene* scene, GamutEntity entity, const float xyzw[4]);
    int (*get_scale)(GamutScene* scene, GamutEntity entity, float out_xyz[3]);
    int (*set_scale)(GamutScene* scene, GamutEntity entity, const float xyz[3]);
    GamutEntity (*parent)(GamutScene* scene, GamutEntity entity);
} GamutSceneV1;

/* ---- "gamut.functions.1" -------------------------------------------------------------- */
/* Named functions callable from Luau (`plugins.call("name", args)`) and from other plugins.
 * Arguments and results are JSON text so they cross the ABI without shared types. */
#define GAMUT_FUNCTIONS_INTERFACE_1 "gamut.functions.1"
typedef struct GamutCallResult GamutCallResult; /* opaque, valid during the call */
typedef int (*GamutFunctionFn)(void* user, const char* args_json, GamutCallResult* result);
typedef struct GamutFunctionsV1 {
    uint32_t struct_size;
    /* Registers "<plugin>.<name>". Only valid during init; names are unique per host. */
    int (*register_function)(GamutHost* host, const char* name, GamutFunctionFn fn, void* user);
    /* Sets the call's JSON result (must parse; defaults to null). */
    void (*set_result)(GamutCallResult* result, const char* json);
    /* Fails the call with a message (the function should then return GAMUT_PLUGIN_ERROR). */
    void (*set_error)(GamutCallResult* result, const char* message);
    /* Calls a registered function by full name; the result JSON is copied into `buffer`
     * (truncated to cap) and its full length returned through `out_len`. */
    int (*call)(GamutHost* host, const char* full_name, const char* args_json, char* buffer, size_t cap,
                size_t* out_len);
} GamutFunctionsV1;

/* ---- "gamut.editor.1" (API 1.1) -------------------------------------------------------- */
/* Studio commands. Served only when the plugin is loaded by Gamut Studio (manifest target
 * "editor"); players return NULL, so check the pointer and skip editor features there. */
#define GAMUT_EDITOR_INTERFACE_1 "gamut.editor.1"
/* Runs on the scene open in the Studio (never on a Play session). Everything the command changes
 * is recorded as one undo step named after the command. Return GAMUT_PLUGIN_OK, or
 * GAMUT_PLUGIN_ERROR after host->set_error / notify to report why it did nothing. */
typedef int (*GamutCommandFn)(void* user, GamutScene* scene);
typedef struct GamutEditorV1 {
    uint32_t struct_size;
    /* Adds "<plugin>.<name>" to the Studio Plugins menu and command search, shown as `label`
     * (any text, e.g. "Scatter Rocks"). Only valid during init; names are [a-z0-9_]. */
    int (*add_command)(GamutHost* host, const char* name, const char* label, GamutCommandFn fn, void* user);
    /* Shows a Studio status message (is_error: 1 also writes it to the Console as an error). */
    void (*notify)(GamutHost* host, const char* message, int is_error);
} GamutEditorV1;

/* ---- "gamut.components.1" (API 1.3) ---------------------------------------------------- */
/* Plugin components (ADR-0966): named JSON objects on entities, saved in scene files like any
 * component ({"components": {"<name>": {...}}}). Use a name of your own, e.g. "orbit.Orbit";
 * names of engine components are refused. Served in players and in Studio. The setters fail
 * (GAMUT_PLUGIN_ERROR) inside a parallel system and on a read-only scene (Studio panels,
 * inspectors and gizmos: change data there with GamutUiV1 fields or a command). */
#define GAMUT_COMPONENTS_INTERFACE_1 "gamut.components.1"
#define GAMUT_NO_COMPONENT ((size_t)-1)
typedef int (*GamutEntityFn)(void* user, GamutEntity entity); /* return non-zero to stop */
typedef struct GamutComponentsV1 {
    uint32_t struct_size;
    int (*has)(GamutScene* scene, GamutEntity entity, const char* component);
    /* Copies the component's JSON object (NUL-terminated, truncated to cap) and returns its full
     * length, or GAMUT_NO_COMPONENT when the entity has none. */
    size_t (*get_json)(GamutScene* scene, GamutEntity entity, const char* component, char* buffer, size_t cap);
    /* Adds or replaces the component; `json` must be a JSON object. */
    int (*set_json)(GamutScene* scene, GamutEntity entity, const char* component, const char* json);
    int (*remove)(GamutScene* scene, GamutEntity entity, const char* component);
    /* Calls fn for every live entity that has the component, in entity order. */
    void (*each)(GamutScene* scene, const char* component, GamutEntityFn fn, void* user);
} GamutComponentsV1;

/* ---- "gamut.editor.2" (API 1.3) -------------------------------------------------------- */
/* Studio extensions (ADR-0966): panels, inspectors for plugin components, Add Component
 * entries and viewport gizmos, beside v1's commands. Editor target only (NULL in players).
 * Every add_* is only valid during init. Callbacks run on the Studio's UI thread every frame
 * they are visible, so keep them cheap; their GamutScene is read-only. */
#define GAMUT_EDITOR_INTERFACE_2 "gamut.editor.2"
typedef void (*GamutPanelFn)(void* user, GamutUi* ui, GamutScene* scene);
typedef void (*GamutInspectorFn)(void* user, GamutUi* ui, GamutScene* scene, GamutEntity entity);
typedef void (*GamutGizmoFn)(void* user, GamutDraw* draw, GamutScene* scene, GamutEntity entity);
typedef struct GamutEditorV2 {
    uint32_t struct_size;
    int (*add_command)(GamutHost* host, const char* name, const char* label, GamutCommandFn fn, void* user);
    void (*notify)(GamutHost* host, const char* message, int is_error);
    /* A dockable window listed under Window > Plugin Panels, titled `title`. */
    int (*add_panel)(GamutHost* host, const char* name, const char* title, GamutPanelFn fn, void* user);
    /* Draws the Inspector section of `component` (a plugin component) for the selected entity.
     * Without one, the Inspector edits the component's numbers, booleans and strings itself. */
    int (*add_inspector)(GamutHost* host, const char* component, GamutInspectorFn fn, void* user);
    /* Lists `component` in Add Component as `label` under "Plugins"; adding it stores
     * `defaults_json` (a JSON object, NULL = {}). */
    int (*add_component_type)(GamutHost* host, const char* component, const char* label, const char* defaults_json);
    /* Draws lines in the viewport for each selected entity that has `component`. */
    int (*add_gizmo)(GamutHost* host, const char* component, GamutGizmoFn fn, void* user);
    /* Runs one of this plugin's commands after the current frame (with its undo step): how a
     * panel button changes the scene. `name` as given to add_command. */
    int (*request_command)(GamutHost* host, const char* name);
    /* Gizmo drawing, world space, colours 0..1. */
    void (*draw_line)(GamutDraw* draw, const float a[3], const float b[3], const float rgba[4]);
    void (*draw_circle)(GamutDraw* draw, const float center[3], const float normal[3], float radius, const float rgba[4]);
    /* A draggable point (ADR-1071; check struct_size covers this field, older Studios lack it):
     * `key` of the gizmo's component holds [x, y, z] in the entity's local space (missing: the
     * origin). Studio draws a square at it; dragging it in the viewport moves it on the
     * horizontal plane through it (Shift: facing the camera), writing `key` live, and the
     * release is one undo step. rgba NULL: yellow. */
    void (*handle_point)(GamutDraw* draw, const char* key, const float rgba[4]);
} GamutEditorV2;

/* ---- "gamut.ui.1" (API 1.3) ------------------------------------------------------------ */
/* Widgets for panels and inspectors (editor target only). Widgets return 1 when the user
 * changed the value this frame (button: was pressed). Labels are unique within a callback.
 * The field_* widgets read and write a key of the component an inspector is drawing (missing
 * keys show `fallback`); their edits get undo. Outside an inspector they draw nothing and
 * return 0. */
#define GAMUT_UI_INTERFACE_1 "gamut.ui.1"
typedef struct GamutUiV1 {
    uint32_t struct_size;
    void (*text)(GamutUi* ui, const char* text);
    void (*text_muted)(GamutUi* ui, const char* text);
    void (*heading)(GamutUi* ui, const char* text);
    void (*separator)(GamutUi* ui);
    void (*same_line)(GamutUi* ui);
    int (*button)(GamutUi* ui, const char* label);
    int (*checkbox)(GamutUi* ui, const char* label, int* value);
    int (*slider_float)(GamutUi* ui, const char* label, float* value, float min, float max);
    int (*drag_float3)(GamutUi* ui, const char* label, float value[3], float speed);
    int (*input_text)(GamutUi* ui, const char* label, char* buffer, size_t cap);
    int (*color_edit)(GamutUi* ui, const char* label, float rgba[4]);
    /* `items`: labels separated by '\0', ending with an empty one ("a\0b\0\0"). */
    int (*combo)(GamutUi* ui, const char* label, int* index, const char* items);
    int (*field_float)(GamutUi* ui, const char* key, const char* label, float min, float max, float fallback);
    int (*field_int)(GamutUi* ui, const char* key, const char* label, int min, int max, int fallback);
    int (*field_bool)(GamutUi* ui, const char* key, const char* label, int fallback);
    int (*field_text)(GamutUi* ui, const char* key, const char* label, const char* fallback);
    int (*field_vec3)(GamutUi* ui, const char* key, const char* label, const float fallback[3]);
    int (*field_color)(GamutUi* ui, const char* key, const char* label, const float fallback[4]);
} GamutUiV1;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* GAMUT_PLUGIN_H */
