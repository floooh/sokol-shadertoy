#pragma once

typedef struct {
    int initial_tex_width;
    int initial_tex_height;
    const char* default_snippet;
} ui_desc_t;

void ui_init(const ui_desc_t* desc);
void ui_shutdown(void);
void ui_draw(sg_view tex_view, sg_sampler smp);
