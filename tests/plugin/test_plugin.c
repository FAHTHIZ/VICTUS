#include <stddef.h>
/* SPDX-License-Identifier: Apache-2.0 */
/* Test plugin built in several modes (TEST_PLUGIN_MODE) for tests/plugin/plugin_tests.cpp. */
#include "gamut/plugin/gamut_plugin.h"

#include <stdio.h>
#include <string.h>

#define MODE_OK 0
#define MODE_FAIL_INIT 1
#define MODE_NEWER_API 2
#define MODE_NO_ENTRY 3
#define MODE_PARALLEL 4 /* also registers gamut.systems.2 systems (ADR-0708) */

static const GamutHostApi* g_host;
static const GamutLogV1* g_log;
static const GamutSystemsV1* g_systems;
static const GamutSceneV1* g_scene;
static const GamutFunctionsV1* g_functions;
static const GamutEditorV1* g_editor; /* NULL unless loaded by an editor host */
static const GamutEditorV2* g_editor2;
static const GamutComponentsV1* g_components;
static const GamutUiV1* g_ui; /* only when the host serves gamut.ui.1 (Studio) */
static int g_panel_draws;
static int g_panel_create_refused;
static int g_inspector_draws;
static int g_ticks;

static void mover(void* user, GamutScene* scene, float dt) {
    (void)user;
    GamutEntity e = g_scene->find_by_name(scene, "Mover");
    float p[3];
    if (e == GAMUT_NULL_ENTITY || g_scene->get_position(scene, e, p) != GAMUT_PLUGIN_OK) return;
    p[0] += dt;
    g_scene->set_position(scene, e, p);
    ++g_ticks;
    if (g_ticks == 1) {
        GamutEntity child = g_scene->create(scene, "PluginChild", e);
        float s[3] = {2.0f, 2.0f, 2.0f};
        g_scene->set_scale(scene, child, s);
    }
}

static int greet(void* user, const char* args, GamutCallResult* result) {
    (void)user;
    (void)args;
    g_functions->set_result(result, "\"hello\"");
    return GAMUT_PLUGIN_OK;
}
static int echo(void* user, const char* args, GamutCallResult* result) {
    (void)user;
    g_functions->set_result(result, args);
    return GAMUT_PLUGIN_OK;
}
static int ticks(void* user, const char* args, GamutCallResult* result) {
    char buf[32];
    (void)user;
    (void)args;
    snprintf(buf, sizeof buf, "%d", g_ticks);
    g_functions->set_result(result, buf);
    return GAMUT_PLUGIN_OK;
}
static void nop_system(void* user, GamutScene* scene, float dt) {
    (void)user;
    (void)scene;
    (void)dt;
}
/* Returns the add_system result when called after init (must be an error). */
static int late_add(void* user, const char* args, GamutCallResult* result) {
    char buf[16];
    (void)user;
    (void)args;
    snprintf(buf, sizeof buf, "%d", g_systems->add_system(g_host->host, "late", GAMUT_PHASE_UPDATE, nop_system, NULL));
    g_functions->set_result(result, buf);
    return GAMUT_PLUGIN_OK;
}
static int fail(void* user, const char* args, GamutCallResult* result) {
    (void)user;
    (void)args;
    g_functions->set_error(result, "nope");
    return GAMUT_PLUGIN_ERROR;
}
/* args: a JSON string naming another plugin function; returns that function's result. */
static int relay(void* user, const char* args, GamutCallResult* result) {
    char name[128];
    char out[256];
    size_t len = strlen(args), n = 0;
    (void)user;
    if (len < 2 || args[0] != '"' || len - 2 >= sizeof name) {
        g_functions->set_error(result, "expected a string");
        return GAMUT_PLUGIN_ERROR;
    }
    memcpy(name, args + 1, len - 2);
    name[len - 2] = '\0';
    if (g_functions->call(g_host->host, name, "null", out, sizeof out, &n) != GAMUT_PLUGIN_OK) {
        g_functions->set_error(result, "relay target failed");
        return GAMUT_PLUGIN_ERROR;
    }
    g_functions->set_result(result, out);
    return GAMUT_PLUGIN_OK;
}

#if TEST_PLUGIN_MODE == MODE_PARALLEL
/* gamut.systems.2: a parallel transform writer that also tries a structural change, an
 * every-other-pass system and one ordered after the parallel one. */
static const GamutSystemsV2* g_systems2;
static int g_spin_ticks, g_refused, g_slow_ticks, g_after_ok = 1;
static float g_slow_dt;
static void spin(void* user, GamutScene* scene, float dt) {
    GamutEntity e = g_scene->find_by_name(scene, "Spinner");
    float p[3];
    (void)user;
    if (e == GAMUT_NULL_ENTITY || g_scene->get_position(scene, e, p) != GAMUT_PLUGIN_OK) return;
    p[1] += dt;
    g_scene->set_position(scene, e, p);
    if (g_scene->create(scene, "NotAllowed", GAMUT_NULL_ENTITY) == GAMUT_NULL_ENTITY) ++g_refused;
    ++g_spin_ticks;
}
static void slow(void* user, GamutScene* scene, float dt) {
    (void)user;
    (void)scene;
    ++g_slow_ticks;
    g_slow_dt += dt;
}
static void after_spin(void* user, GamutScene* scene, float dt) {
    (void)user;
    (void)scene;
    (void)dt;
    if (g_spin_ticks == 0) g_after_ok = 0; /* must run after spin in every pass */
}
static int parallel_report(void* user, const char* args, GamutCallResult* result) {
    char buf[160];
    (void)user;
    (void)args;
    snprintf(buf, sizeof buf, "{\"spin\":%d,\"refused\":%d,\"slow\":%d,\"slow_dt\":%.4f,\"after_ok\":%d}", g_spin_ticks,
             g_refused, g_slow_ticks, (double)g_slow_dt, g_after_ok);
    g_functions->set_result(result, buf);
    return GAMUT_PLUGIN_OK;
}
static int register_v2(void) {
    GamutSystemOptions o;
    memset(&o, 0, sizeof o);
    o.struct_size = sizeof o;
    o.parallel = 1;
    o.reads = "Name, Hierarchy";
    o.writes = "Transform";
    if (g_systems2->add_system(g_host->host, "spin", GAMUT_PHASE_UPDATE, spin, NULL, &o) != GAMUT_PLUGIN_OK) return 0;
    memset(&o, 0, sizeof o);
    o.struct_size = sizeof o;
    o.interval = 2;
    o.offset = 1;
    if (g_systems2->add_system(g_host->host, "slow", GAMUT_PHASE_UPDATE, slow, NULL, &o) != GAMUT_PLUGIN_OK) return 0;
    memset(&o, 0, sizeof o);
    o.struct_size = sizeof o;
    o.after = "plugin.parallel.spin";
    if (g_systems2->add_system(g_host->host, "after_spin", GAMUT_PHASE_UPDATE, after_spin, NULL, &o) != GAMUT_PLUGIN_OK)
        return 0;
    /* Rejected: offset outside the interval, a struct from an unknown older SDK. */
    o.interval = 2;
    o.offset = 2;
    if (g_systems2->add_system(g_host->host, "bad_offset", GAMUT_PHASE_UPDATE, slow, NULL, &o) == GAMUT_PLUGIN_OK) return 0;
    o.offset = 0;
    o.struct_size = 8;
    if (g_systems2->add_system(g_host->host, "bad_size", GAMUT_PHASE_UPDATE, slow, NULL, &o) == GAMUT_PLUGIN_OK) return 0;
    /* NULL options: a plain serial system. */
    if (g_systems2->add_system(g_host->host, "plain", GAMUT_PHASE_POST_UPDATE, slow, NULL, NULL) != GAMUT_PLUGIN_OK) return 0;
    g_slow_ticks = 0;
    return g_functions->register_function(g_host->host, "parallel_report", parallel_report, NULL) == GAMUT_PLUGIN_OK;
}
#endif

/* Studio commands (gamut.editor.1). */
static int cmd_spawn(void* user, GamutScene* scene) {
    float p[3] = {1.0f, 2.0f, 3.0f};
    GamutEntity e;
    (void)user;
    e = g_scene->create(scene, "PluginCube", GAMUT_NULL_ENTITY);
    if (e == GAMUT_NULL_ENTITY) return GAMUT_PLUGIN_ERROR;
    g_scene->set_position(scene, e, p);
    g_scene->create(scene, "PluginCubeChild", e);
    g_editor->notify(g_host->host, "spawned", 0);
    return GAMUT_PLUGIN_OK;
}
static int cmd_clear(void* user, GamutScene* scene) {
    GamutEntity e;
    (void)user;
    while ((e = g_scene->find_by_name(scene, "PluginCube")) != GAMUT_NULL_ENTITY) g_scene->destroy(scene, e);
    return GAMUT_PLUGIN_OK;
}
static int cmd_noop(void* user, GamutScene* scene) {
    (void)user;
    (void)scene;
    return GAMUT_PLUGIN_OK;
}
static int cmd_broken(void* user, GamutScene* scene) {
    (void)user;
    (void)scene;
    g_host->set_error(g_host->host, "nothing selected");
    return GAMUT_PLUGIN_ERROR;
}
/* Studio extensions (gamut.editor.2, gamut.components.1; ADR-0966). */
static int cmd_tag(void* user, GamutScene* scene) {
    char buf[128];
    GamutEntity e;
    (void)user;
    e = g_scene->find_by_name(scene, "PluginCube");
    if (e == GAMUT_NULL_ENTITY) return GAMUT_PLUGIN_ERROR;
    if (g_components->set_json(scene, e, "Transform", "{}") == GAMUT_PLUGIN_OK) return GAMUT_PLUGIN_ERROR;
    if (g_components->set_json(scene, e, "test.Spinner", "not json") == GAMUT_PLUGIN_OK) return GAMUT_PLUGIN_ERROR;
    if (g_components->set_json(scene, e, "test.Spinner", "{\"speed\":4}") != GAMUT_PLUGIN_OK) return GAMUT_PLUGIN_ERROR;
    if (!g_components->has(scene, e, "test.Spinner")) return GAMUT_PLUGIN_ERROR;
    if (g_components->get_json(scene, e, "test.Spinner", buf, sizeof buf) == GAMUT_NO_COMPONENT) return GAMUT_PLUGIN_ERROR;
    if (strstr(buf, "speed") == NULL) return GAMUT_PLUGIN_ERROR;
    if (g_components->get_json(scene, e, "test.Missing", buf, sizeof buf) != GAMUT_NO_COMPONENT) return GAMUT_PLUGIN_ERROR;
    g_components->set_json(scene, e, "test.Temp", "{}");
    if (g_components->remove(scene, e, "test.Temp") != GAMUT_PLUGIN_OK) return GAMUT_PLUGIN_ERROR;
    return GAMUT_PLUGIN_OK;
}
static int count_entity(void* user, GamutEntity e) {
    (void)e;
    ++*(int*)user;
    return 0;
}
static void panel_stats(void* user, GamutUi* ui, GamutScene* scene) {
    int spinners = 0;
    char line[64];
    (void)user;
    ++g_panel_draws;
    if (g_scene->create(scene, "Nope", GAMUT_NULL_ENTITY) == GAMUT_NULL_ENTITY) ++g_panel_create_refused;
    g_components->each(scene, "test.Spinner", count_entity, &spinners);
    snprintf(line, sizeof line, "spinners: %d", spinners);
    if (g_ui && ui) {
        g_ui->heading(ui, "Spinner Stats");
        g_ui->text(ui, line);
        if (g_ui->button(ui, "Tag Cube")) g_editor2->request_command(g_host->host, "tag");
    } else {
        g_editor2->request_command(g_host->host, "noop");
    }
}
static void inspect_spinner(void* user, GamutUi* ui, GamutScene* scene, GamutEntity e) {
    (void)user;
    (void)scene;
    (void)e;
    ++g_inspector_draws;
    if (g_ui && ui) {
        g_ui->field_float(ui, "speed", "Speed", 0.0f, 10.0f, 1.0f);
        g_ui->field_bool(ui, "enabled", "Enabled", 1);
    }
}
static void gizmo_spinner(void* user, GamutDraw* draw, GamutScene* scene, GamutEntity e) {
    float p[3] = {0, 0, 0}, up[3] = {0, 1, 0}, top[3], red[4] = {1, 0, 0, 1};
    (void)user;
    g_scene->get_position(scene, e, p);
    top[0] = p[0];
    top[1] = p[1] + 1.0f;
    top[2] = p[2];
    g_editor2->draw_line(draw, p, top, red);
    g_editor2->draw_circle(draw, p, up, 0.5f, NULL);
    /* Draggable handle (ADR-1071): hosts older than the field skip it. */
    if (g_editor2->struct_size >= offsetof(GamutEditorV2, handle_point) + sizeof(g_editor2->handle_point) &&
        g_editor2->handle_point)
        g_editor2->handle_point(draw, "target", NULL);
}
static int editor2_report(void* user, const char* args, GamutCallResult* result) {
    char buf[96];
    (void)user;
    (void)args;
    snprintf(buf, sizeof buf, "{\"panel\":%d,\"refused\":%d,\"inspector\":%d,\"ui\":%s}", g_panel_draws,
             g_panel_create_refused, g_inspector_draws, g_ui ? "true" : "false");
    g_functions->set_result(result, buf);
    return GAMUT_PLUGIN_OK;
}

static int has_editor(void* user, const char* args, GamutCallResult* result) {
    (void)user;
    (void)args;
    g_functions->set_result(result, g_editor ? "true" : "false");
    return GAMUT_PLUGIN_OK;
}

static int plugin_init(void* user) {
    (void)user;
    g_log->write(g_host->host, GAMUT_LOG_INFO, "init");
#if TEST_PLUGIN_MODE == MODE_PARALLEL
    g_systems2 = (const GamutSystemsV2*)g_host->get_interface(g_host->host, GAMUT_SYSTEMS_INTERFACE_2);
    if (!g_systems2 || !register_v2()) return 1;
#endif
    if (g_systems->add_system(g_host->host, "mover", GAMUT_PHASE_UPDATE, mover, NULL) != GAMUT_PLUGIN_OK) return 1;
    if (g_systems->add_system(g_host->host, "bad", 99, mover, NULL) == GAMUT_PLUGIN_OK) return 1;
    g_functions->register_function(g_host->host, "greet", greet, NULL);
    g_functions->register_function(g_host->host, "echo", echo, NULL);
    g_functions->register_function(g_host->host, "ticks", ticks, NULL);
    g_functions->register_function(g_host->host, "late_add", late_add, NULL);
    g_functions->register_function(g_host->host, "fail", fail, NULL);
    g_functions->register_function(g_host->host, "relay", relay, NULL);
    if (g_functions->register_function(g_host->host, "greet", greet, NULL) == GAMUT_PLUGIN_OK) return 1;
    g_functions->register_function(g_host->host, "has_editor", has_editor, NULL);
    if (g_editor) {
        if (g_editor->add_command(g_host->host, "spawn", "Spawn Plugin Cube", cmd_spawn, NULL) != GAMUT_PLUGIN_OK) return 1;
        if (g_editor->add_command(g_host->host, "spawn", "again", cmd_spawn, NULL) == GAMUT_PLUGIN_OK) return 1;
        if (g_editor->add_command(g_host->host, "Bad Name", "x", cmd_spawn, NULL) == GAMUT_PLUGIN_OK) return 1;
        g_editor->add_command(g_host->host, "clear", "Clear Plugin Cubes", cmd_clear, NULL);
        g_editor->add_command(g_host->host, "noop", "Do Nothing", cmd_noop, NULL);
        g_editor->add_command(g_host->host, "broken", "", cmd_broken, NULL);
    }
    if (g_editor2) {
        g_editor2->add_command(g_host->host, "tag", "Tag Plugin Cube", cmd_tag, NULL);
        if (g_editor2->add_panel(g_host->host, "stats", "Spinner Stats", panel_stats, NULL) != GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->add_panel(g_host->host, "stats", "again", panel_stats, NULL) == GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->add_inspector(g_host->host, "test.Spinner", inspect_spinner, NULL) != GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->add_inspector(g_host->host, "Transform", inspect_spinner, NULL) == GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->add_gizmo(g_host->host, "test.Spinner", gizmo_spinner, NULL) != GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->add_component_type(g_host->host, "test.Spinner", "Spinner",
                                          "{\"speed\":1.5,\"enabled\":true,\"label\":\"spin\"}") != GAMUT_PLUGIN_OK)
            return 1;
        if (g_editor2->add_component_type(g_host->host, "test.Bad", "Bad", "[1]") == GAMUT_PLUGIN_OK) return 1;
        if (g_editor2->request_command(g_host->host, "noop") == GAMUT_PLUGIN_OK) return 1; /* not during init */
    }
    g_functions->register_function(g_host->host, "editor2_report", editor2_report, NULL);
#if TEST_PLUGIN_MODE == MODE_FAIL_INIT
    g_host->set_error(g_host->host, "boom");
    return GAMUT_PLUGIN_ERROR;
#else
    return GAMUT_PLUGIN_OK;
#endif
}
static void plugin_shutdown(void* user) {
    (void)user;
    g_log->write(g_host->host, GAMUT_LOG_INFO, "shutdown");
}

#if TEST_PLUGIN_MODE == MODE_NO_ENTRY
GAMUT_PLUGIN_EXPORT int some_other_symbol(void) { return 0; }
#else
GAMUT_PLUGIN_EXPORT int gamut_plugin_entry(const GamutHostApi* host, GamutPluginDesc* out) {
    if (host->api_major != GAMUT_PLUGIN_API_MAJOR) return GAMUT_PLUGIN_ERROR;
    g_host = host;
    g_log = (const GamutLogV1*)host->get_interface(host->host, GAMUT_LOG_INTERFACE_1);
    g_systems = (const GamutSystemsV1*)host->get_interface(host->host, GAMUT_SYSTEMS_INTERFACE_1);
    g_scene = (const GamutSceneV1*)host->get_interface(host->host, GAMUT_SCENE_INTERFACE_1);
    g_functions = (const GamutFunctionsV1*)host->get_interface(host->host, GAMUT_FUNCTIONS_INTERFACE_1);
    if (!g_log || !g_systems || !g_scene || !g_functions) return GAMUT_PLUGIN_ERROR;
    if (host->get_interface(host->host, "gamut.does_not_exist.1") != NULL) return GAMUT_PLUGIN_ERROR;
    g_editor = (const GamutEditorV1*)host->get_interface(host->host, GAMUT_EDITOR_INTERFACE_1);
    g_editor2 = (const GamutEditorV2*)host->get_interface(host->host, GAMUT_EDITOR_INTERFACE_2);
    g_components = (const GamutComponentsV1*)host->get_interface(host->host, GAMUT_COMPONENTS_INTERFACE_1);
    g_ui = (const GamutUiV1*)host->get_interface(host->host, GAMUT_UI_INTERFACE_1);
    if (!g_components) return GAMUT_PLUGIN_ERROR;
    out->struct_size = sizeof *out;
    out->api_major = GAMUT_PLUGIN_API_MAJOR;
#if TEST_PLUGIN_MODE == MODE_NEWER_API
    out->api_minor = GAMUT_PLUGIN_API_MINOR + 1;
#else
    out->api_minor = GAMUT_PLUGIN_API_MINOR;
#endif
    out->user = NULL;
    out->init = plugin_init;
    out->shutdown = plugin_shutdown;
    return GAMUT_PLUGIN_OK;
}
#endif
