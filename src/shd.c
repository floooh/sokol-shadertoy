#include "shd.h"
#include "sokol_gfx.h"
#include "sokol_log.h"
#include <stdio.h> // snprintf
#include <assert.h>

#define SKCC_IMPL
#define SKCC_SOKOL_GLUE
#if defined(SOKOL_D3D11)
#define SKCC_ENABLE_HLSL
#elif defined(SOKOL_METAL)
#define SKCC_ENABLE_MSL
#elif defined(SOKOL_GLCORE) || defined(SOKOL_GLES3)
#define SKCC_ENABLE_GLSL
#elif defined(SOKOL_WGPU)
#define SKCC_ENABLE_WGSL
#elif defined(SOKOL_VULKAN)
#define SKCC_ENABLE_SPIRV_VK
#endif
#include "skcc.h"

#define MAX_SOURCE_SIZE (1024 * 1024)

static struct {
    skcc_slangs_t slangs;
    bool success;
    int line_offset;    // lines in 'outer' before the snippet
    int snippet_lines;  // lines in the last compiled snippet
} state;

static char source_buffer[MAX_SOURCE_SIZE];

static const char* outer =
"@vs shd_vs\n" \
"void main() {\n" \
"    float x = (gl_VertexIndex << 1) & 2;\n" \
"    float y = gl_VertexIndex & 2;\n" \
"    gl_Position = vec4(vec2(x, y) * 2.0 - 1.0, 0.0, 1.0);\n" \
"}\n" \
"@end\n" \
"\n" \
"@fs shd_fs\n" \
"layout(binding=0) uniform shadertoy_params {\n" \
"    vec3  iResolution;\n" \
"    float iTime;\n" \
"    vec4  iMouse;\n" \
"    vec4  iDate;\n" \
"    vec4  iChannelTime;\n" \
"    vec4  iChannelResolution[4];\n" \
"    float iTimeDelta;\n" \
"    float iFrameRate;\n" \
"    float iSampleRate;\n" \
"    int   iFrame;\n" \
"};\n" \
"%s\n" \
"out vec4 shadertoy_out_color;\n" \
"void main() {\n" \
"    vec4 color = vec4(0.0, 0.0, 0.0, 1.0);\n" \
"    mainImage(color, gl_FragCoord.xy);\n" \
"    color.w = 1.0;\n" \
"    shadertoy_out_color = color;\n" \
"}\n" \
"@end\n" \
"@program shd shd_vs shd_fs\n";

static const char* def_snippet =
"void mainImage(out vec4 frag_color, in vec2 fragCoord) {\n" \
"    frag_color = vec4(fragCoord / iResolution.xy, 0.0, 1.0);\n" \
"}\n";

void shd_init(void) {
    skcc_setup(&(skcc_desc_t){
        .logger.func = slog_func,
    });

    switch (sg_query_backend()) {
        case SG_BACKEND_GLCORE: state.slangs.glsl410 = true; break;
        case SG_BACKEND_GLES3: state.slangs.glsl300es = true; break;
        case SG_BACKEND_D3D11: state.slangs.hlsl5 = true; break;
        case SG_BACKEND_METAL_IOS: state.slangs.metal_ios = true; break;
        case SG_BACKEND_METAL_MACOS: state.slangs.metal_macos = true; break;
        case SG_BACKEND_METAL_SIMULATOR: state.slangs.metal_sim = true; break;
        case SG_BACKEND_WGPU: state.slangs.wgsl = true; break;
        case SG_BACKEND_VULKAN: state.slangs.spirv_vk = true; break;
        default: break;
    }

    const char* p = strstr(outer, "%s");
    assert(p);
    for (const char* c = outer; c < p; c++) {
        if (*c == '\n') {
            state.line_offset += 1;
        }
    }

    shd_compile(def_snippet);
}

void shd_shutdown(void) {
    skcc_shutdown();
}

const char* shd_default_snippet(void) {
    return def_snippet;
}

bool shd_compile(const char* snippet) {

    state.snippet_lines = 1;
    for (const char* c = snippet; *c; c++) {
        if (*c == '\n') {
            state.snippet_lines += 1;
        }
    }

    snprintf(source_buffer, sizeof(source_buffer), outer, snippet);
    state.success = skcc_compile(&(skcc_compile_desc_t){
        .slangs = state.slangs,
        .source = source_buffer,
    });
    return state.success;
}

bool shd_success(void) {
    return state.success;
}

const sg_shader_desc* shd_shader_desc(void) {
    if (state.success) {
        return skcc_shader_desc("shd", sg_query_backend());
    } else {
        return 0;
    }
}

int shd_num_messages(void) {
    return skcc_num_messages();
}

shd_message_t shd_message(int index) {
    const skcc_message_t msg = skcc_message(index);
    int line = msg.line - state.line_offset;
    if ((msg.line == 0) || (line < 1) || (line > state.snippet_lines)) {
        line = 0;
    }
    return (shd_message_t) {
        .error = (msg.type == 0),
        .line = line,
        .column = msg.column,
        .text = msg.text,
    };
}