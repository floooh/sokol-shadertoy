#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif


void ui_editor_init(const char* default_snippet);
void ui_editor_shutdown(void);
void ui_editor_draw(void);
void ui_editor_set_text(const char* text);
const char* ui_editor_get_text(void);
bool ui_editor_changed(void);
void ui_editor_undo(void);
void ui_editor_redo(void);
bool ui_editor_can_undo(void);
bool ui_editor_can_redo(void);
void ui_editor_cut(void);
void ui_editor_copy(void);
void ui_editor_paste(void);
void ui_editor_clear_errors(void);
void ui_editor_add_error(int line, bool is_error, const char* msg);

#ifdef __cplusplus
}
#endif