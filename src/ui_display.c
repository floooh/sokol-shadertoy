#include "ui_display.h"
#include "cimgui.h"
#include "sokol_app.h"
#include "sokol_imgui.h"

static struct {
    int width;
    int height;
} state;

void ui_display_init(int initial_tex_width, int initial_tex_height) {
    state.width = initial_tex_width;
    state.height = initial_tex_height;
}

void ui_display_shutdown(void) {
    // FIXME
}

static ImTextureRef imtexref(ImTextureID tex_id) {
    return (ImTextureRef){ ._TexID = tex_id };
}

void ui_display_draw(sg_view tex_view, sg_sampler smp) {
    const ImVec2 size = igGetContentRegionAvail();
    if (!igIsWindowAppearing()) {
        state.width = (int)size.x;
        state.height = (int)size.y;
    }
    igImage(imtexref(simgui_imtextureid_with_sampler(tex_view, smp)), (ImVec2){ state.width, state.height });
}

int ui_display_width(void) {
    return state.width;
}

int ui_display_height(void) {
    return state.height;
}