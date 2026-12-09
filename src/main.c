#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_args.h"
#include "sokol_log.h"
#include "sokol_glue.h"
#include "cimgui.h"
#include "sokol_imgui.h"
#include "sokol_gfx_imgui.h"
#include "sokol_app_imgui.h"
#include "ui.h"

static void init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    sgimgui_setup(&(sgimgui_desc_t){0});
    sappimgui_setup();
    simgui_setup(&(simgui_desc_t){0});
    ui_init();
}

static void frame(void) {
    sappimgui_track_frame();
    simgui_new_frame(&(simgui_frame_desc_t){
        .width = sapp_width(),
        .height = sapp_height(),
        .delta_time = sapp_frame_duration(),
        .dpi_scale = sapp_dpi_scale(),
    });

    ui_draw();

    simgui_flush();
    sg_begin_pass(&(sg_pass){ .swapchain = sglue_swapchain() });
    simgui_draw();
    sg_end_pass();
    sg_commit();
}

static void shutdown(void) {
    ui_shutdown();
    simgui_shutdown();
    sappimgui_shutdown();
    sgimgui_shutdown();
    sg_shutdown();
}

static void input(const sapp_event* ev) {
    sappimgui_track_event(ev);
    simgui_handle_event(ev);
}

sapp_desc sokol_main(int argc, char* argv[]) {
    sargs_setup(&(sargs_desc){ .argc = argc, .argv = argv });
    return (sapp_desc){
        .init_cb = init,
        .frame_cb = frame,
        .event_cb = input,
        .cleanup_cb = shutdown,
        .width = 1024,
        .height = 768,
        .window_title = "sokol-shadertoy",
        .enable_clipboard = true,
        .sample_count = 1,
        .high_dpi = true,
        .depth_format = SAPP_PIXELFORMAT_NONE,
        .clipboard_size = 16*1024,
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}
