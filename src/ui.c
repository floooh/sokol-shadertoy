#include "cimgui.h"
#include "cimgui_internal.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_app_imgui.h"
#include "sokol_gfx_imgui.h"
#include "ui.h"

void ui_init(void) {
    igGetIO()->ConfigFlags |= ImGuiConfigFlags_DockingEnable;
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
            if (igMenuItem("Undo")) {
                // FIXME
            }
            if (igMenuItem("Redo")) {
                // FIXME
            }
            igSeparator();
            if (igMenuItem("Cut")) {
                // FIXME
            }
            if (igMenuItem("Copy")) {
                // FIXME
            }
            if (igMenuItem("Paste")) {
                // FIXME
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

void ui_draw(void) {
    ui_menu();

    ImGuiID dockspace_id = igGetID("MainDockSpace");
    if (!igDockBuilderGetNode(dockspace_id)) {
        ui_dock_layout(dockspace_id);
    }
    igDockSpaceOverViewportEx(dockspace_id, igGetMainViewport(), ImGuiDockNodeFlags_None, 0);

    if (igBegin("Editor", 0, 0)) {
        // FIXME
    }
    igEnd();
    if (igBegin("Display", 0, 0)) {
        // FIXME
    }
    igEnd();
    if (igBegin("Log", 0, 0)) {
        // FIXME
    }
    igEnd();

    sgimgui_draw();
    sappimgui_draw();
}