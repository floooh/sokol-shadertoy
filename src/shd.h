#pragma once
#include "sokol_gfx.h"

typedef struct {
    float   iResolution[3];
    float   iTime;
    float   iMouse[4];
    float   iDate[4];
    float   iChannelTime[4];
    float   iChannelResolution[4][4];
    float   iTimeDelta;
    float   iFrameRate;
    float   iSampleRate;
    int32_t iFrame;
} shd_params_t;   // 144 bytes

typedef struct {
    bool error;         // false: warning
    int line;           // 1-based line in the snippet, 0: outside the snippet or unknown
    int column;         // 1-based, 0: unknown
    const char* text;   // valid until the next shd_compile()
} shd_message_t;

void shd_init(void);
void shd_shutdown(void);
const char* shd_default_snippet(void);
bool shd_compile(const char* snippet);
bool shd_success(void);
// returns null when shd_success() is false
const sg_shader_desc* shd_shader_desc(void);
int shd_num_messages(void);
shd_message_t shd_message(int index);
