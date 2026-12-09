#include <TextEditor.h>
#include "ui_editor.h"
#include <string.h>
#include <assert.h>

static struct {
    TextEditor* editor = nullptr;
    std::string text_cache;
    bool text_changed = false;
} state;

extern "C" {

void ui_editor_init(void) {
    assert(nullptr == state.editor);
    state.editor = new TextEditor();
    state.editor->SetLanguage(TextEditor::LookupLanguage("GLSL"));
    state.editor->SetPalette(TextEditor::GetDarkPalette());
    state.editor->SetChangeCallback([] { state.text_changed = true; }, 500); // 500ms debounce
}

void ui_editor_shutdown(void) {
    assert(state.editor);
    delete state.editor;
    state.editor = nullptr;
}

void ui_editor_draw(void) {
    assert(state.editor);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    state.editor->Render("##editor");
    ImGui::PopFont();
}

void ui_editor_set_text(const char* text) {
    assert(state.editor);
    state.editor->SetText(text);
}

const char* ui_editor_get_text(void) {
    assert(state.editor);
    state.text_cache = state.editor->GetText();
    return state.text_cache.c_str();
}

bool ui_editor_changed(void) {
    bool res = state.text_changed;
    state.text_changed = false;
    return res;
}

void ui_editor_undo(void) {
    assert(state.editor);
    state.editor->Undo();
}

void ui_editor_redo(void) {
    assert(state.editor);
    state.editor->Redo();
}

bool ui_editor_can_undo(void) {
    assert(state.editor);
    return state.editor->CanUndo();
}

bool ui_editor_can_redo(void) {
    assert(state.editor);
    return state.editor->CanRedo();
}

void ui_editor_cut(void) {
    assert(state.editor);
    state.editor->Cut();
}

void ui_editor_copy(void) {
    assert(state.editor);
    state.editor->Copy();
}

void ui_editor_paste(void) {
    assert(state.editor);
    state.editor->Paste();
}

void ui_editor_clear_errors(void) {
    assert(state.editor);
    state.editor->ClearMarkers();
}

void ui_editor_add_error(int line, const char* msg) {
    assert(state.editor);
    assert(line > 0);
    // AddMarker is 0-based, compile errors are 1-based
    state.editor->AddMarker((size_t)(line - 1), IM_COL32(255, 80, 80, 255), IM_COL32(255, 80, 80, 64), msg, msg);
}

} // extern "C"