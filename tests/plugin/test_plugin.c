/* SPDX-License-Identifier: Apache-2.0 */
/* Test plugin built in several modes (TEST_PLUGIN_MODE) for tests/plugin/plugin_tests.cpp. */
#include "gamut/plugin/gamut_plugin.h"

#include <stdio.h>
#include <string.h>

#define MODE_OK 0
#define MODE_FAIL_INIT 1
#define MODE_NEWER_API 2
#define MODE_NO_ENTRY 3

static const GamutHostApi* g_host;
static const GamutLogV1* g_log;
static const GamutSystemsV1* g_systems;
static const GamutSceneV1* g_scene;
static const GamutFunctionsV1* g_functions;
static const GamutEditorV1* g_editor; /* NULL unless loaded by an editor host */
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
static int has_editor(void* user, const char* args, GamutCallResult* result) {
    (void)user;
    (void)args;
    g_functions->set_result(result, g_editor ? "true" : "false");
    return GAMUT_PLUGIN_OK;
}

static int plugin_init(void* user) {
    (void)user;
    g_log->write(g_host->host, GAMUT_LOG_INFO, "init");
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
