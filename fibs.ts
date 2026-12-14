import { Builder, Configurer } from 'jsr:@floooh/fibs@^1';

export function configure(c: Configurer) {
    c.addImport({
        name: 'libs',
        url: 'https://github.com/floooh/fibs-libs',
        files: ['sokol.ts'],
    });
    c.addImport({
        name: 'extras',
        url: 'https://github.com/floooh/fibs-extras',
        files: [
            'emscripten.ts',
            'macos.ts',
            'windows.ts',
            'stdoptions.ts',
            'linux-threads.ts',
            'vscode.ts',
            'sokolshdc.ts',
        ],
    });
    c.addImport({
        name: 'dcimgui',
        url: 'https://github.com/floooh/dcimgui',
        files: ['fibs-docking.ts'],
    })
    c.addImport({
        name: 'skcc',
        url: 'https://github.com/floooh/skcc',
        files: ['fibs-skcc-lib.ts']
    });
    c.addImport({
        name: 'ImGuiColorTextEdit',
        url: 'https://github.com/goossens/ImGuiColorTextEdit',
    })
}

export function build(b: Builder): void {
    b.addCmakeVariable('CMAKE_CXX_STANDARD', '17'); // needed by ImGuiColorTextEditor
    b.addTarget('texteditor', 'lib', (t) => {
        t.setDir(b.importDir('ImGuiColorTextEdit'));
        t.addSources([
            'TextEditor.cpp',
            'TextEditor.h',
            'TextEditorLanguages.h',
        ]);
        t.addIncludeDirectories(['.']);
        t.addDependencies(['imgui-docking']);
    });
    b.addTarget({
        name: 'sokol-shadertoy',
        type: 'windowed-exe',
        dir: 'src',
        sources: [
            'main.c',
            'gfx.c',
            'shd.c',
            'filedialog.c',
            'ui.c',
            'ui_display.c',
            'ui_editor.cc',
            'util.c',
            'sokol.c',
        ],
        deps: ['sokol', 'texteditor', 'skcc-lib'],
    });
}
