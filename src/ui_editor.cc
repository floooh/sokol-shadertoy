#include <TextEditor.h>
#include "shd.h"
#include "ui_editor.h"
#include <assert.h>
#include <map>
#include <string>

static struct {
    TextEditor* editor = nullptr;
    std::string text_cache;
    bool text_changed = false;
    std::map<int, std::string> marker_texts;
} state;

extern "C" {

void ui_editor_init(const char* default_snippet) {
    assert(nullptr == state.editor);
    state.editor = new TextEditor();
    state.editor->SetLanguage(TextEditor::LookupLanguage("GLSL"));
    state.editor->SetPalette(TextEditor::GetDarkPalette());
    state.editor->SetChangeCallback([] { state.text_changed = true; }, 500); // 500ms debounce
    state.editor->SetText(default_snippet);

    if (ImGui::GetIO().ConfigMacOSXBehaviors) {
        using F = TextEditor::Function;
        TextEditor::KeyMappings km = state.editor->GetKeyMappings();
        km.insertMapping(ImGuiMod_Ctrl | ImGuiKey_LeftArrow, false, F::moveToStartOfLine);
        km.insertMapping(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_LeftArrow, false, F::moveToStartOfLineAndSelect);
        km.insertMapping(ImGuiMod_Ctrl | ImGuiKey_RightArrow, false, F::moveToEndOfLine);
        km.insertMapping(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_RightArrow, false, F::moveToEndOfLineAndSelect);
        state.editor->SetKeyMappings(km);
    }
}

void ui_editor_shutdown(void) {
    assert(state.editor);
    delete state.editor;
    state.editor = nullptr;
    state.marker_texts.clear();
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
    state.marker_texts.clear();
}

void ui_editor_add_error(int line, bool is_error, const char* msg) {
    assert(state.editor);
    assert(line > 0);
    // TextEditor keeps one marker per line, merge messages on the same line
    std::string& text = state.marker_texts[line];
    if (!text.empty()) {
        text += "\n";
    }
    text += msg;
    const ImU32 col = is_error ? IM_COL32(255, 80, 80, 255) : IM_COL32(255, 200, 60, 255);
    const ImU32 bg  = is_error ? IM_COL32(255, 80, 80, 64)  : IM_COL32(255, 200, 60, 48);
    // AddMarker is 0-based, compile errors are 1-based
    state.editor->AddMarker((size_t)(line - 1), col, bg, text, text);
}

} // extern "C"