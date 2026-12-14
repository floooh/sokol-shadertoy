import { Builder, ConfigDesc, Configurer, Project, log, util } from 'jsr:@floooh/fibs@^1';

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
    // forward the sokol-gfx backend from the config options
    // (undefined in the builtin configs: sokol.ts auto-selects the backend)
    c.addImportOptions((p: Project) => {
        // like sokol-samples: no Closure pass for Emscripten + WebGPU until
        // https://issues.chromium.org/issues/529689760 is fixed
        let emscUseClosure = true;
        if (p.activeConfig().name.startsWith('wgpu-emsc')) {
            log.warn('disabling Emscripten Closure pass (see: https://issues.chromium.org/issues/529689760)');
            emscUseClosure = false;
        }
        return {
            sokol: { backend: p.activeConfig().options.backend },
            emscripten: { useClosure: emscUseClosure },
        };
    });
    addVulkanConfigs(c);
    addWebGPUConfigs(c);
}

function addVulkanConfigs(c: Configurer) {
    const win = { platform: 'windows', compiler: 'msvc' };
    const linux = { platform: 'linux' };
    const ninja = { generator: 'ninja' };
    const vscode = { generator: 'ninja', opener: 'vscode' };
    const release = { buildMode: 'release' };
    const debug = { buildMode: 'debug' };
    const vk = { options: { backend: 'vulkan' } };
    const configs = [
        { ...linux, ...vscode, ...debug, ...vk, name: 'vk-linux-vscode-debug' },
        { ...linux, ...vscode, ...release, ...vk, name: 'vk-linux-vscode-release' },
        { ...linux, ...ninja, ...debug, ...vk, name: 'vk-linux-ninja-debug' },
        { ...linux, ...ninja, ...release, ...vk, name: 'vk-linux-ninja-release' },
        { ...win, ...vscode, ...debug, ...vk, name: 'vk-win-vscode-debug' },
        { ...win, ...vscode, ...release, ...vk, name: 'vk-win-vscode-release' },
        { ...win, ...ninja, ...debug, ...vk, name: 'vk-win-ninja-debug' },
        { ...win, ...ninja, ...release, ...vk, name: 'vk-win-ninja-release' },
    ] as ConfigDesc[];
    configs.forEach((config) => c.addConfig(config));
}

function addWebGPUConfigs(c: Configurer) {
    // same as the 'emsc-*' configs in fibs-extras/emscripten.ts
    const emsc: ConfigDesc = {
        name: 'emsc',
        platform: 'emscripten',
        compiler: 'clang',
        runner: 'emscripten',
        buildMode: 'debug',
        toolchainFile: `${c.sdkDir()}/emsdk/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake`,
        cmakeVariables: {
            CMAKE_EXECUTABLE_SUFFIX: '.html',
        },
        validate: () => {
            if (!util.dirExists(`${c.sdkDir()}/emsdk`)) {
                return {
                    valid: false,
                    hints: [`Emscripten SDK not installed (run 'fibs emsdk install')`],
                };
            } else {
                return { valid: true, hints: [] };
            }
        },
    };
    const ninja = { generator: 'ninja' };
    const vscode = { generator: 'ninja', opener: 'vscode' };
    const release = { buildMode: 'release' };
    const debug = { buildMode: 'debug' };
    const wgpu = { options: { backend: 'wgpu' } };
    const configs = [
        { ...emsc, ...vscode, ...debug, ...wgpu, name: 'wgpu-emsc-vscode-debug' },
        { ...emsc, ...vscode, ...release, ...wgpu, name: 'wgpu-emsc-vscode-release' },
        { ...emsc, ...ninja, ...debug, ...wgpu, name: 'wgpu-emsc-ninja-debug' },
        { ...emsc, ...ninja, ...release, ...wgpu, name: 'wgpu-emsc-ninja-release' },
    ] as ConfigDesc[];
    configs.forEach((config) => c.addConfig(config));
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
