#pragma once
#include "sokol_gfx.h"
#include "shd.h"

typedef struct {
    int initial_tex_width;
    int initial_tex_height;
    const sg_shader_desc* shader_desc;
} gfx_desc_t;

void gfx_init(const gfx_desc_t* desc);
void gfx_shutdown(void);
void gfx_update_size(int width, int height);
void gfx_update_shader(const sg_shader_desc* shd_desc);
sg_view gfx_tex_view(void);
sg_sampler gfx_sampler(void);
void gfx_draw_pass(const shd_params_t* shd_params);