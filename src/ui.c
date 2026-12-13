#include "cimgui.h"
#include "cimgui_internal.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_app_imgui.h"
#include "sokol_gfx_imgui.h"
#include "ui.h"
#include "ui_editor.h"
#include "ui_display.h"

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

static void ui_menu(void) {
    if (igBeginMainMenuBar()) {
        if (igBeginMenu("File")) {
            if (igMenuItem("Open...")) {
                // FIXME
            }
            if (igMenuItem("Save As...")) {
                // FIXME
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
        igEndMainMenuBar();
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