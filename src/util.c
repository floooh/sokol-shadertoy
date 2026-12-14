#include "util.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

#if defined(__EMSCRIPTEN__)
EM_JS(int, util_js_is_chromium, (void), {
    const ua = navigator.userAgentData;
    const is_chromium = !!ua && ua.brands.some((b) => b.brand === 'Chromium');
    return is_chromium ? 1 : 0;
});
#endif

bool util_is_chromium_or_native(void) {
    #if defined(__EMSCRIPTEN__)
        static int is_chromium = -1;
        if (is_chromium < 0) {
            is_chromium = util_js_is_chromium();
        }
        return is_chromium == 1;
    #else
        return true;
    #endif
}