#include "cimgui.h"
#include "cimgui_internal.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_app_imgui.h"
#include "sokol_gfx_imgui.h"
#include "ui.h"
#include "ui_editor.h"
#include "ui_display.h"
#include "filedialog.h"
#include "util.h"
#include <memory.h>

#define UI_MAX_SOURCE_SIZE (1024 * 1024)

void ui_init(const ui_desc_t* desc) {
    assert(desc);
    assert((desc->initial_tex_width > 0) && (desc->initial_tex_height > 0));
    assert(desc->default_snippet);
    igGetIO()->ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ui_editor_init(desc->default_snippet);
    ui_display_init(desc->initial_tex_width, desc->initial_tex_height);
}

void ui_shutdown(void) {
    ui_display_shutdown();
    ui_editor_shutdown();
}

static const void* ui_parent_window(void) {
    #if defined(__EMSCRIPTEN__)
        return 0;
    #elif defined(__APPLE__)
        return sapp_macos_get_window();
    #elif defined(_WIN32)
        return sapp_win32_get_hwnd();
    #elif defined(__linux__)
        return sapp_x11_get_window();
    #else
        return 0;
    #endif
}

static void ui_load_cb(const fdlg_load_response_t* r) {
    if (r->opened) {
        if (r->file_size <= UI_MAX_SOURCE_SIZE) {
            fdlg_bind_buffer((fdlg_range_t){
                .ptr = malloc(r->file_size + 1),
                .size = r->file_size,
            });
        }
    } else if (r->loaded) {
        char* text = (char*)r->buffer.ptr;
        text[r->data.size] = 0; // safe because alloc size is +1
        ui_editor_set_text(text);
    }
    if (r->finished) {
        free((void*)r->buffer.ptr);
    }
}

static void ui_save_cb(const fdlg_save_response_t* r) {
    free(r->user_data);
}

static void ui_save(bool last_file) {
    const char* src = ui_editor_get_text();
    const size_t len = strlen(src);
    char* text = malloc(len + 1);
    memcpy(text, src, len + 1);
    const bool started = fdlg_save(&(fdlg_save_desc_t){
        .title = "Save Shader",
        .default_name = "shader.glsl",
        .parent_window = ui_parent_window(),
        .last_file = last_file,
        .data = { .ptr = text, .size = len },
        .callback = ui_save_cb,
        .user_data = text,
    });
    if (!started) {
        free(text);
    }
}

static void ui_open(void) {
    fdlg_load(&(fdlg_load_desc_t){
        .title = "Open Shader",
        .parent_window = ui_parent_window(),
        .callback = ui_load_cb,
    });
}

static void ui_menu(void) {
    if (igBeginMainMenuBar()) {
        if (igBeginMenu("File")) {
            const bool osx = igGetIO()->ConfigMacOSXBehaviors;
            const bool idle = !fdlg_busy();
            if (igMenuItemEx("Open...", osx ? "Cmd+O" : "Ctrl+O", false, idle)) {
                ui_open();
            }
            if (igMenuItemEx("Save", osx ? "Cmd+S" : "Ctrl+S", false, idle)) {
                ui_save(true);
            }
            if (igMenuItemEx("Save As...", osx ? "Cmd+Shift+S" : "Ctrl+Shift+S", false, idle)) {
                ui_save(false);
            }
            igEndMenu();
        }
        if (igBeginMenu("Edit")) {
            if (igMenuItemEx("Undo", 0, false, ui_editor_can_undo())) {
                ui_editor_undo();
            }
            if (igMenuItemEx("Redo", 0, false, ui_editor_can_redo())) {
                ui_editor_redo();
            }
            igSeparator();
            if (igMenuItem("Cut")) {
                ui_editor_cut();
            }
            if (igMenuItem("Copy")) {
                ui_editor_copy();
            }
            if (igMenuItem("Paste")) {
                ui_editor_paste();
            }
            igEndMenu();
        }
        if (igBeginMenu("Sokol")) {
            sgimgui_draw_menu("Gfx");
            sappimgui_draw_menu("App");
            igEndMenu();
        }
        if (!util_is_chromium_or_native()) {
            const char* msg = "Works best in Chrome";
            const float w = igCalcTextSize(msg).x;
            const float avail = igGetContentRegionAvail().x;
            if (avail > w) {
                igSetCursorPosX(igGetCursorPosX() + avail - w);
            }
            igTextColored((ImVec4){ 1.0f, 0.8f, 0.2f, 1.0f }, "%s", msg);
            igSetItemTooltip("Saving is not fully supported on non-Chrome browsers.");
        }
        igEndMainMenuBar();
    }
}

static void ui_shortcuts(void) {
    const ImGuiInputFlags flags = ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused;
    if (igShortcut(ImGuiMod_Ctrl | ImGuiKey_O, flags)) {
        ui_open();
    }
    if (igShortcut(ImGuiMod_Ctrl | ImGuiKey_S, flags)) {
        ui_save(true);
    }
    if (igShortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, flags)) {
        ui_save(false);
    }
}

static void ui_dock_layout(ImGuiID dockspace_id) {
    const ImGuiViewport* vp = igGetMainViewport();
    igDockBuilderRemoveNode(dockspace_id);
    igDockBuilderAddNodeEx(dockspace_id, ImGuiDockNodeFlags_DockSpace);
    igDockBuilderSetNodeSize(dockspace_id, vp->WorkSize);

    ImGuiID top, bottom, left, right;
    igDockBuilderSplitNode(dockspace_id, ImGuiDir_Down, 0.25f, &bottom, &top);
    igDockBuilderSplitNode(top, ImGuiDir_Left, 0.5f, &left, &right);

    igDockBuilderDockWindow("Editor", left);
    igDockBuilderDockWindow("Display", right);
    igDockBuilderDockWindow("Log", bottom);
    igDockBuilderFinish(dockspace_id);
}

void ui_draw(sg_view tex_view, sg_sampler smp) {
    ui_shortcuts();
    ui_menu();

    ImGuiID dockspace_id = igGetID("MainDockSpace");
    if (!igDockBuilderGetNode(dockspace_id)) {
        ui_dock_layout(dockspace_id);
    }
    const ImGuiDockNodeFlags dock_node_flags =
        ImGuiDockNodeFlags_NoUndocking |
        ImGuiDockNodeFlags_NoWindowMenuButton |
        ImGuiDockNodeFlags_NoDockingOverMe |
        ImGuiDockNodeFlags_NoDockingSplit |
        ImGuiDockNodeFlags_NoTabBar;
    igDockSpaceOverViewportEx(dockspace_id, igGetMainViewport(), dock_node_flags, 0);

    if (igBegin("Editor", 0, 0)) {
        ui_editor_draw();
    }
    igEnd();
    if (igBegin("Display", 0, 0)) {
        ui_display_draw(tex_view, smp);
    }
    igEnd();
    if (igBegin("Log", 0, 0)) {
        // FIXME
    }
    igEnd();

    sgimgui_draw();
    sappimgui_draw();
}