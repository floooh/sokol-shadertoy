#include "ui_display.h"
#include "cimgui.h"
#include "sokol_app.h"
#include "sokol_imgui.h"
#include <assert.h>
#include <math.h>

static struct {
    int width;
    int height;
    float mouse[4]; // shadertoy's iMouse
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
    const ImVec2 region_size = igGetContentRegionAvail();
    if (!igIsWindowAppearing()) {
        state.width = (int)region_size.x;
        state.height = (int)region_size.y;
    }
    if ((state.width <= 0) || (state.height <= 0)) {
        return;
    }
    const ImVec2 pos = igGetCursorScreenPos();
    const ImVec2 size = { (float)state.width, (float)state.height };
    igImageEx(imtexref(simgui_imtextureid_with_sampler(tex_view, smp)),
        size,
        // flip image via uvs
        (ImVec2){ 0.0f, 1.0f },     // uv0
        (ImVec2){ 1.0f, 0.0f });    // uv1

    // store mouse pos via an invisible button over the image
    igSetCursorScreenPos(pos);
    igInvisibleButton("##display", size, ImGuiButtonFlags_MouseButtonLeft);

    // mouse position in ShaderToy convention: pixels, bottom-left origin
    const ImVec2 mp = igGetMousePos();
    const float mx = floorf(mp.x - pos.x);
    const float my = floorf((pos.y + size.y) - mp.y);
    if (igIsItemActive()) {
        // mouse button pressed
        state.mouse[0] = mx;
        state.mouse[1] = my;
        if (igIsItemActivated()) {
            // click frame: zw = click position
            state.mouse[2] = mx;
            state.mouse[3] = my;
        } else {
            state.mouse[3] = -fabsf(state.mouse[3]);
        }
    } else {
        // released: xy keeps the last position, zw go negative
        state.mouse[2] = -fabsf(state.mouse[2]);
        state.mouse[3] = -fabsf(state.mouse[3]);
    }
}

int ui_display_width(void) {
    return state.width;
}

int ui_display_height(void) {
    return state.height;
}

float ui_display_mouse(int i) {
    assert((i >= 0) && (i < 4));
    return state.mouse[i];
}