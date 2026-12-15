#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_args.h"
#include "sokol_log.h"
#include "sokol_glue.h"
#include "cimgui.h"
#include "sokol_imgui.h"
#include "sokol_gfx_imgui.h"
#include "sokol_app_imgui.h"
#include "sokol_filedialog.h"
#include "gfx.h"
#include "shd.h"
#include "ui.h"
#include "ui_display.h"
#include "ui_editor.h"

#define INITIAL_TEX_WIDTH (256)
#define INITIAL_TEX_HEIGHT (256)

static struct {
    double time;
    uint32_t frame;
} state;

static void init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    sgimgui_setup(&(sgimgui_desc_t){0});
    sappimgui_setup();
    simgui_setup(&(simgui_desc_t){0});
    sfdlg_setup(&(sfdlg_desc_t){
        .logger.func = slog_func,
    });
    shd_init();
    gfx_init(&(gfx_desc_t){
        .initial_tex_width = INITIAL_TEX_WIDTH,
        .initial_tex_height = INITIAL_TEX_HEIGHT,
        .shader_desc = shd_shader_desc(),
    });
    ui_init(&(ui_desc_t){
        .initial_tex_width = INITIAL_TEX_WIDTH,
        .initial_tex_height = INITIAL_TEX_HEIGHT,
        .default_snippet = shd_default_snippet(),
    });
}

static void frame(void) {
    sfdlg_dowork();
    const double dt = sapp_frame_duration();
    state.time += dt;
    state.frame += 1;
    sappimgui_track_frame();
    simgui_new_frame(&(simgui_frame_desc_t){
        .width = sapp_width(),
        .height = sapp_height(),
        .delta_time = sapp_frame_duration(),
        .dpi_scale = sapp_dpi_scale(),
    });

    if (ui_editor_changed()) {
        if (shd_compile(ui_editor_get_text())) {
            gfx_update_shader(shd_shader_desc());
            state.frame = 0;
            state.time = 0.0;
        }
        ui_editor_clear_errors();
        for (int i = 0; i < shd_num_messages(); i++) {
            const shd_message_t msg = shd_message(i);
            ui_editor_add_error((msg.line > 0) ? msg.line : 1, msg.error, msg.text);
        }
    }

    gfx_update_size(ui_display_width(), ui_display_height());
    ui_draw(gfx_tex_view(), gfx_sampler());

    // the offscreen shadertoy render pass
    gfx_draw_pass(&(shd_params_t){
        .iResolution = {
            (float)ui_display_width(),
            (float)ui_display_height(),
            1.0f
        },
        .iTime = (float)state.time,
        .iTimeDelta = (float)dt,
        .iFrame = (int32_t)(state.frame & 0x7FFFFFFF),
        .iFrameRate = (float)(1.0 / dt),
        .iMouse = {
            [0] = ui_display_mouse(0),
            [1] = ui_display_mouse(1),
            [2] = ui_display_mouse(2),
            [3] = ui_display_mouse(3),
        },
        // FIXME: other params
    });

    // the display/ui pass
    simgui_flush();
    sg_begin_pass(&(sg_pass){ .swapchain = sglue_swapchain() });
    simgui_draw();
    sg_end_pass();
    sg_commit();
}

static void shutdown(void) {
    ui_shutdown();
    shd_shutdown();
    sfdlg_shutdown();
    gfx_shutdown();
    simgui_shutdown();
    sappimgui_shutdown();
    sgimgui_shutdown();
    sg_shutdown();
}

static void input(const sapp_event* ev) {
    sappimgui_track_event(ev);
    simgui_handle_event(ev);
    // on browser, consume certain hotkeys
    #if defined(__EMSCRIPTEN__)
    if ((ev->type == SAPP_EVENTTYPE_KEY_DOWN) &&
        (ev->modifiers & (SAPP_MODIFIER_CTRL | SAPP_MODIFIER_SUPER)) &&
        ((ev->key_code == SAPP_KEYCODE_S) || (ev->key_code == SAPP_KEYCODE_O)))
    {
        sapp_consume_event();
    }
    #endif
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
