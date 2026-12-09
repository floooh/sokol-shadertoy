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
}

export function build(b: Builder): void {
    b.addTarget({
        name: 'sokol-shadertoy',
        type: 'windowed-exe',
        dir: 'src',
        sources: ['main.c', 'ui.c', 'sokol.c'],
        deps: ['sokol', 'imgui-docking'],
    });
}
