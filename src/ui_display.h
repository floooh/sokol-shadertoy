#pragma once
#include "sokol_gfx.h"

void ui_display_init(int initial_tex_width, int initial_tex_height);
void ui_display_shutdown(void);
void ui_display_draw(sg_view tex_view, sg_sampler smp);
int ui_display_width(void);
int ui_display_height(void);
float ui_display_mouse(int i);
