#include "gfx.h"
#include <assert.h>
#include "shd.h"
#include "sokol_app.h"

static struct {
    int width;
    int height;
    sg_image img;
    sg_view tex_view;
    sg_view att_view;
    sg_sampler smp;
    sg_shader shd;
    sg_pipeline pip;
    double time;
    uint32_t frame;
} state;

void gfx_init(const gfx_desc_t* desc) {
    assert(desc);
    assert((desc->initial_tex_width > 0) && (desc->initial_tex_height > 0));
    assert(desc->shader_desc);
    state.smp = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_NEAREST,
        .mag_filter = SG_FILTER_NEAREST,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
    });
    // dummy image
    gfx_update_size(desc->initial_tex_width, desc->initial_tex_height);
    gfx_update_shader(desc->shader_desc);
}

void gfx_shutdown(void) {
    sg_destroy_view(state.tex_view);
    sg_destroy_view(state.att_view);
    sg_destroy_image(state.img);
    sg_destroy_sampler(state.smp);
    sg_destroy_pipeline(state.pip);
    sg_destroy_shader(state.shd);
}

void gfx_update_size(int width, int height) {
    assert((width > 0) && (height > 0));
    if ((width != state.width) || (height != state.height)) {
        state.width = width;
        state.height = height;
        sg_destroy_view(state.tex_view);
        sg_destroy_view(state.att_view);
        sg_destroy_image(state.img);
        state.img = sg_make_image(&(sg_image_desc){
            .usage.color_attachment = true,
            .width = state.width,
            .height = state.height,
            .pixel_format = SG_PIXELFORMAT_RGBA8,
            .sample_count = 1,
        });
        state.tex_view = sg_make_view(&(sg_view_desc){
            .texture.image = state.img,
        });
        state.att_view = sg_make_view(&(sg_view_desc){
            .color_attachment.image = state.img,
        });
    }
}

void gfx_update_shader(const sg_shader_desc* desc) {
    assert(desc);
    sg_destroy_pipeline(state.pip);
    state.pip.id = SG_INVALID_ID;
    sg_destroy_shader(state.shd);
    state.shd.id = SG_INVALID_ID;
    state.shd = sg_make_shader(desc);
    if (state.shd.id) {
        state.pip = sg_make_pipeline(&(sg_pipeline_desc){
            .shader = state.shd,
            .depth = {
                .write_enabled = false,
                .pixel_format = SG_PIXELFORMAT_NONE,
            },
            .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8,
        });
        state.time = 0.0;
        state.frame = 0;
    }
}

void gfx_draw_pass(void) {
    const double dt = sapp_frame_duration();
    state.time += dt;
    state.frame += 1;
    sg_begin_pass(&(sg_pass){
        .action = {
            .colors[0] = {
                .load_action = SG_LOADACTION_CLEAR,
                .clear_value = { 0.0f, 0.0f, 0.0f, 1.0f },
            },
        },
        .attachments.colors[0] = state.att_view,
    });
    if (state.pip.id) {
        sg_apply_pipeline(state.pip);
        const shd_params_t shd_params = {
            .iResolution = { (float)state.width, (float)state.height, 1.0f },
            .iTime = (float)state.time,
            .iTimeDelta = (float)dt,
            .iFrame = (int32_t)(state.frame & 0x7FFFFFFF),
            .iFrameRate = (float)(1.0 / dt),
            // FIXME: other params
        };
        sg_apply_uniforms(0, &SG_RANGE(shd_params));
        sg_draw(0, 3, 1);
    }
    sg_end_pass();
}

sg_view gfx_tex_view(void) {
    assert(state.tex_view.id);
    return state.tex_view;
}

sg_sampler gfx_sampler(void) {
    assert(state.smp.id);
    return state.smp;
}
