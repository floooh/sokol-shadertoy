/*
    filedialog.c -- see filedialog.h

    LLM MAINTAINED: this file was written and is maintained by an LLM (Claude).
    It is a prototype for a future sokol header (sokol_filedialog.h).
*/
#include "filedialog.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

//-- platform detection --------------------------------------------------------
#if defined(__EMSCRIPTEN__)
    #define _FDLG_EMSCRIPTEN (1)
#elif defined(_WIN32)
    #define _FDLG_WIN32 (1)
#elif defined(__APPLE__)
    #include <TargetConditionals.h>
    #if defined(TARGET_OS_OSX) && TARGET_OS_OSX
        #define _FDLG_MACOS (1)
    #else
        #define _FDLG_DUMMY (1)
    #endif
#elif defined(__linux__) && !defined(__ANDROID__)
    #define _FDLG_LINUX (1)
#else
    #define _FDLG_DUMMY (1)
#endif

#if defined(_FDLG_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
    #define NOMINMAX
    #endif
    #include <windows.h>
    #include <objbase.h>
    #include <shobjidl.h>
    #if defined(_MSC_VER)
    #pragma comment(lib, "ole32")
    #pragma comment(lib, "shell32")
    #pragma comment(lib, "user32")
    #endif
#elif defined(_FDLG_EMSCRIPTEN)
    #include <emscripten/emscripten.h>
#else
    #include <sys/types.h>
    #include <sys/stat.h>
    #include <fcntl.h>
    #include <unistd.h>
    #include <errno.h>
#endif
#if defined(_FDLG_MACOS)
    #if !defined(__OBJC__)
    #error "filedialog.c must be compiled as Objective-C on macOS"
    #endif
    #import <Cocoa/Cocoa.h>
#endif
#if defined(_FDLG_LINUX)
    #include <time.h>
    #include <stdlib.h>
    #include <spawn.h>
    #include <fcntl.h>
    #include <unistd.h>
    #include <signal.h>
    #include <errno.h>
    #include <sys/types.h>
    #include <sys/wait.h>
    extern char** environ;
#endif

#if defined(__GNUC__) || defined(__clang__)
#define _FDLG_PRIVATE __attribute__((unused)) static
#else
#define _FDLG_PRIVATE static
#endif

//-- state ---------------------------------------------------------------------

// the dialog parameters for the backends
typedef struct {
    bool save;
    const char* title;
    const char* default_folder;
    const char* default_name;   // save only
    const void* parent_window;
} _fdlg_show_t;

// the load or save operation in progress:
//
//  fdlg_load()/fdlg_save() => dialog (backend) => dialog_done
//      => [load: 'opened' callback] => file I/O (web: async, io_pending => io_done)
//      => last callback
typedef struct {
    bool active;                // from fdlg_load()/fdlg_save() until the last callback
    bool is_save;
    bool dialog_done;           // the backend has a dialog result (error and path)
    bool io_pending;            // web: async load or save started
    bool io_done;               // web: async load or save finished
    bool in_opened_callback;    // for the fdlg_bind_buffer() check
    fdlg_error_t error;
    uint64_t file_size;
    size_t size;                // loaded or written bytes
    fdlg_range_t buffer;        // load
    fdlg_range_t data;          // save
    void (*load_callback)(const fdlg_load_response_t*);
    void (*save_callback)(const fdlg_save_response_t*);
    void* user_data;
    char path[FDLG_MAX_PATH_LENGTH];
} _fdlg_op_t;

#if defined(_FDLG_WIN32)
typedef struct {
    // written by the main thread before the dialog thread starts
    HANDLE thread;
    DWORD thread_id;
    bool save;
    HWND owner;
    wchar_t title[256];
    wchar_t folder[FDLG_MAX_PATH_LENGTH];
    wchar_t name[FDLG_MAX_PATH_LENGTH];
    // written by the dialog thread, read after the thread has ended
    fdlg_error_t error;
    wchar_t result[FDLG_MAX_PATH_LENGTH];
    // main thread scratch for file I/O
    wchar_t io_path[FDLG_MAX_PATH_LENGTH];
} _fdlg_win32_t;
#endif

#if defined(_FDLG_LINUX)
#define _FDLG_LINUX_MAX_ARGS (32)
typedef struct {
    bool active;
    pid_t pid;
    int fd;             // read end of the child process' stdout pipe
    size_t len;
    bool overflow;
    char out[FDLG_MAX_PATH_LENGTH + 1];         // +1 for the trailing newline
    char args[3 * FDLG_MAX_PATH_LENGTH];        // zero-separated argv strings
    const char* argv[_FDLG_LINUX_MAX_ARGS + 1];
} _fdlg_linux_t;
#endif

static struct {
    bool valid;
    bool in_shutdown;   // inside fdlg_shutdown(), late backend results are ignored
    bool in_callback;   // inside a user callback, see _fdlg_check_not_in_callback()
    fdlg_desc_t desc;
    _fdlg_op_t op;
    // the last successfully loaded or saved file, for fdlg_save() with
    // 'last_file' (web: the save picker's file handle in Module.fdlg_last_handle)
    char last_path[FDLG_MAX_PATH_LENGTH];
    #if defined(_FDLG_WIN32)
    _fdlg_win32_t win32;
    #elif defined(_FDLG_LINUX)
    _fdlg_linux_t lnx;
    #endif
} _fdlg;

// Incremented in fdlg_setup() and *not* cleared in fdlg_shutdown(). Async
// completions (macOS completion handler, JS promises and events) capture it
// and are dropped if it changed, so that results which arrive after
// fdlg_shutdown() don't leak into a later fdlg_setup().
static uint32_t _fdlg_session;

//-- logging -------------------------------------------------------------------
#define _FDLG_LOGITEM_XMACRO(item,msg) #item ": " msg,
static const char* _fdlg_log_messages[] = {
    FDLG_LOG_ITEMS
};
#undef _FDLG_LOGITEM_XMACRO

_FDLG_PRIVATE void _fdlg_log(fdlg_log_item_t item, uint32_t level, uint32_t line_nr) {
    if (_fdlg.desc.logger.func) {
        _fdlg.desc.logger.func("fdlg", level, (uint32_t)item, _fdlg_log_messages[item], line_nr, __FILE__, _fdlg.desc.logger.user_data);
    }
}
#define _FDLG_ERROR(code) _fdlg_log(FDLG_LOGITEM_##code, 1, __LINE__)
#define _FDLG_WARN(code) _fdlg_log(FDLG_LOGITEM_##code, 2, __LINE__)
#define _FDLG_INFO(code) _fdlg_log(FDLG_LOGITEM_##code, 3, __LINE__)

//-- string helpers ------------------------------------------------------------

// copy a zero-terminated string, returns false if it doesn't fit
_FDLG_PRIVATE bool _fdlg_strcpy(const char* src, char* dst, size_t dst_size) {
    const size_t len = strlen(src);
    if (len >= dst_size) {
        dst[0] = 0;
        return false;
    }
    memcpy(dst, src, len + 1);
    return true;
}

// simple string builder on a fixed buffer
typedef struct {
    char* buf;
    size_t size;
    size_t pos;
    bool overflow;
} _fdlg_strbuf_t;

_FDLG_PRIVATE _fdlg_strbuf_t _fdlg_sb(char* buf, size_t size) {
    _fdlg_strbuf_t sb = { buf, size, 0, false };
    buf[0] = 0;
    return sb;
}

_FDLG_PRIVATE void _fdlg_sb_putc(_fdlg_strbuf_t* sb, char c) {
    if ((sb->pos + 1) < sb->size) {
        sb->buf[sb->pos++] = c;
        sb->buf[sb->pos] = 0;
    } else {
        sb->overflow = true;
    }
}

_FDLG_PRIVATE void _fdlg_sb_puts(_fdlg_strbuf_t* sb, const char* str) {
    while (*str) {
        _fdlg_sb_putc(sb, *str++);
    }
}

//-- common completion functions (called by the backends) ----------------------
// true while the dialog of the current operation is open (no result yet)
_FDLG_PRIVATE bool _fdlg_dialog_open(void) {
    return _fdlg.op.active && !_fdlg.op.dialog_done && !_fdlg.op.io_pending;
}

_FDLG_PRIVATE void _fdlg_dialog_done(fdlg_error_t error) {
    _fdlg.op.error = error;
    _fdlg.op.dialog_done = true;
}

_FDLG_PRIVATE void _fdlg_dialog_done_path(const char* path) {
    if (_fdlg_strcpy(path, _fdlg.op.path, sizeof(_fdlg.op.path))) {
        _fdlg_dialog_done(FDLG_ERROR_NONE);
    } else {
        _FDLG_ERROR(PATH_TOO_LONG);
        _fdlg_dialog_done(FDLG_ERROR_PATH_TOO_LONG);
    }
}

//-- native file I/O -----------------------------------------------------------
#if defined(_FDLG_WIN32)

_FDLG_PRIVATE bool _fdlg_win32_to_wide(const char* src, wchar_t* dst, int dst_num) {
    dst[0] = 0;
    return 0 != MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, dst_num);
}

_FDLG_PRIVATE bool _fdlg_win32_from_wide(const wchar_t* src, char* dst, int dst_size) {
    dst[0] = 0;
    return 0 != WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, dst_size, NULL, NULL);
}

// map GetLastError() after a failed open to FILE_NOT_FOUND or the given error
// (e.g. ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION)
_FDLG_PRIVATE fdlg_error_t _fdlg_win32_open_error(fdlg_error_t other) {
    const DWORD err = GetLastError();
    if ((err == ERROR_FILE_NOT_FOUND) || (err == ERROR_PATH_NOT_FOUND) || (err == ERROR_INVALID_DRIVE)) {
        return FDLG_ERROR_FILE_NOT_FOUND;
    }
    return other;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_file_size(const char* path, uint64_t* out_size) {
    *out_size = 0;
    wchar_t* wpath = _fdlg.win32.io_path;
    if (!_fdlg_win32_to_wide(path, wpath, FDLG_MAX_PATH_LENGTH)) {
        return FDLG_ERROR_PATH_TOO_LONG;
    }
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    if (!GetFileAttributesExW(wpath, GetFileExInfoStandard, &attrs)) {
        return _fdlg_win32_open_error(FDLG_ERROR_READ_FAILED);
    }
    *out_size = ((uint64_t)attrs.nFileSizeHigh << 32) | (uint64_t)attrs.nFileSizeLow;
    return FDLG_ERROR_NONE;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_load(const char* path, void* buf, size_t buf_size, uint64_t* out_file_size) {
    *out_file_size = 0;
    wchar_t* wpath = _fdlg.win32.io_path;
    if (!_fdlg_win32_to_wide(path, wpath, FDLG_MAX_PATH_LENGTH)) {
        return FDLG_ERROR_PATH_TOO_LONG;
    }
    // NOTE: share everything, so that files which another process has open
    // for writing (an editor, a log file) can still be loaded
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE h = CreateFileW(wpath, GENERIC_READ, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return _fdlg_win32_open_error(FDLG_ERROR_READ_FAILED);
    }
    fdlg_error_t err = FDLG_ERROR_NONE;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size)) {
        err = FDLG_ERROR_READ_FAILED;
    } else {
        *out_file_size = (uint64_t)size.QuadPart;
        if (*out_file_size > (uint64_t)buf_size) {
            err = FDLG_ERROR_BUFFER_TOO_SMALL;
        } else {
            uint8_t* dst = (uint8_t*)buf;
            uint64_t remaining = *out_file_size;
            while (remaining > 0) {
                const DWORD chunk = (remaining > 0x40000000) ? 0x40000000 : (DWORD)remaining;
                DWORD num_read = 0;
                if (!ReadFile(h, dst, chunk, &num_read, NULL) || (num_read != chunk)) {
                    err = FDLG_ERROR_READ_FAILED;
                    break;
                }
                dst += chunk;
                remaining -= chunk;
            }
        }
    }
    CloseHandle(h);
    return err;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_save(const char* path, const void* data, size_t size) {
    wchar_t* wpath = _fdlg.win32.io_path;
    if (!_fdlg_win32_to_wide(path, wpath, FDLG_MAX_PATH_LENGTH)) {
        return FDLG_ERROR_PATH_TOO_LONG;
    }
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return FDLG_ERROR_WRITE_FAILED;
    }
    fdlg_error_t err = FDLG_ERROR_NONE;
    const uint8_t* src = (const uint8_t*)data;
    size_t remaining = size;
    while (remaining > 0) {
        const DWORD chunk = (remaining > 0x40000000) ? 0x40000000 : (DWORD)remaining;
        DWORD num_written = 0;
        if (!WriteFile(h, src, chunk, &num_written, NULL) || (num_written != chunk)) {
            err = FDLG_ERROR_WRITE_FAILED;
            break;
        }
        src += chunk;
        remaining -= chunk;
    }
    if (!CloseHandle(h)) {
        err = FDLG_ERROR_WRITE_FAILED;
    }
    return err;
}

#elif !defined(_FDLG_EMSCRIPTEN)

// Only regular files are loaded and saved: a FIFO would block the main thread
// in open() until another process opens the other end, devices and /proc files
// report a size of 0. Files are opened with O_NONBLOCK, so that opening a FIFO
// returns at once (no effect on regular files), then checked with fstat().

// map errno after a failed open to FILE_NOT_FOUND or the given error
_FDLG_PRIVATE fdlg_error_t _fdlg_posix_open_error(fdlg_error_t other) {
    return ((errno == ENOENT) || (errno == ENOTDIR)) ? FDLG_ERROR_FILE_NOT_FOUND : other;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_file_size(const char* path, uint64_t* out_size) {
    *out_size = 0;
    struct stat st;
    if (0 != stat(path, &st)) {
        return _fdlg_posix_open_error(FDLG_ERROR_READ_FAILED);
    }
    if (!S_ISREG(st.st_mode)) {
        return FDLG_ERROR_READ_FAILED;
    }
    *out_size = (uint64_t)st.st_size;
    return FDLG_ERROR_NONE;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_load(const char* path, void* buf, size_t buf_size, uint64_t* out_file_size) {
    *out_file_size = 0;
    int fd;
    do {
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    } while ((fd < 0) && (errno == EINTR));
    if (fd < 0) {
        return _fdlg_posix_open_error(FDLG_ERROR_READ_FAILED);
    }
    fdlg_error_t err = FDLG_ERROR_NONE;
    struct stat st;
    if ((0 != fstat(fd, &st)) || !S_ISREG(st.st_mode)) {
        err = FDLG_ERROR_READ_FAILED;
    } else {
        *out_file_size = (uint64_t)st.st_size;
        if (*out_file_size > (uint64_t)buf_size) {
            err = FDLG_ERROR_BUFFER_TOO_SMALL;
        } else {
            uint8_t* dst = (uint8_t*)buf;
            size_t remaining = (size_t)*out_file_size;
            while (remaining > 0) {
                // NOTE: macOS read() fails for sizes > INT_MAX
                const size_t chunk = (remaining > 0x40000000) ? 0x40000000 : remaining;
                const ssize_t n = read(fd, dst, chunk);
                if (n < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    err = FDLG_ERROR_READ_FAILED;
                    break;
                }
                if (n == 0) {
                    err = FDLG_ERROR_READ_FAILED;   // the file got smaller
                    break;
                }
                dst += n;
                remaining -= (size_t)n;
            }
        }
    }
    close(fd);
    return err;
}

_FDLG_PRIVATE fdlg_error_t _fdlg_native_save(const char* path, const void* data, size_t size) {
    // NOTE: no O_TRUNC, the file is truncated only after the regular file check
    // (opening a FIFO without a reader for writing fails with ENXIO)
    int fd;
    do {
        fd = open(path, O_WRONLY | O_CREAT | O_NONBLOCK | O_CLOEXEC, 0666);
    } while ((fd < 0) && (errno == EINTR));
    if (fd < 0) {
        return FDLG_ERROR_WRITE_FAILED;
    }
    fdlg_error_t err = FDLG_ERROR_NONE;
    struct stat st;
    if ((0 != fstat(fd, &st)) || !S_ISREG(st.st_mode) || (0 != ftruncate(fd, 0))) {
        err = FDLG_ERROR_WRITE_FAILED;
    } else {
        const uint8_t* src = (const uint8_t*)data;
        size_t remaining = size;
        while (remaining > 0) {
            const size_t chunk = (remaining > 0x40000000) ? 0x40000000 : remaining;
            const ssize_t n = write(fd, src, chunk);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }
                err = FDLG_ERROR_WRITE_FAILED;
                break;
            }
            src += n;
            remaining -= (size_t)n;
        }
    }
    if (0 != close(fd)) {
        err = FDLG_ERROR_WRITE_FAILED;
    }
    return err;
}
#endif

//-- macOS backend -------------------------------------------------------------
#if defined(_FDLG_MACOS)

#if __has_feature(objc_arc)
#define _FDLG_OBJC_RETAIN(obj) (obj)
#define _FDLG_OBJC_RELEASE(obj) { obj = nil; }
#else
#define _FDLG_OBJC_RETAIN(obj) [obj retain]
#define _FDLG_OBJC_RELEASE(obj) { [obj release]; obj = nil; }
#endif

// the panel which is currently shown (NSOpenPanel is a subclass of NSSavePanel)
static NSSavePanel* _fdlg_macos_panel;

_FDLG_PRIVATE void _fdlg_macos_done(uint32_t session, NSModalResponse result) {
    if (!_fdlg.valid || _fdlg.in_shutdown || (session != _fdlg_session) || !_fdlg_dialog_open()) {
        return;
    }
    NSURL* url = _fdlg_macos_panel.URL;
    if ((result == NSModalResponseOK) && url) {
        _fdlg_dialog_done_path(url.fileSystemRepresentation);
    } else {
        _fdlg_dialog_done(FDLG_ERROR_CANCELLED);
    }
    _FDLG_OBJC_RELEASE(_fdlg_macos_panel);
}

_FDLG_PRIVATE void _fdlg_backend_show(const _fdlg_show_t* desc) {
    @autoreleasepool {
        NSSavePanel* panel = nil;
        if (desc->save) {
            panel = [NSSavePanel savePanel];
            if (desc->default_name) {
                NSString* name = [NSString stringWithUTF8String:desc->default_name];
                if (name) {
                    panel.nameFieldStringValue = name;
                }
            }
        } else {
            NSOpenPanel* open_panel = [NSOpenPanel openPanel];
            open_panel.canChooseFiles = YES;
            open_panel.canChooseDirectories = NO;
            open_panel.allowsMultipleSelection = NO;
            panel = open_panel;
        }
        panel.canCreateDirectories = YES;
        if (desc->title) {
            // NOTE: current macOS versions don't show the panel title bar, use the message
            NSString* title = [NSString stringWithUTF8String:desc->title];
            if (title) {
                panel.title = title;
                panel.message = title;
            }
        }
        if (desc->default_folder) {
            NSString* folder = [NSString stringWithUTF8String:desc->default_folder];
            if (folder) {
                panel.directoryURL = [NSURL fileURLWithPath:folder isDirectory:YES];
            }
        }
        _fdlg_macos_panel = _FDLG_OBJC_RETAIN(panel);
        const uint32_t session = _fdlg_session;
        void (^handler)(NSModalResponse) = ^(NSModalResponse result) {
            _fdlg_macos_done(session, result);
        };
        if (desc->parent_window) {
            [panel beginSheetModalForWindow:(__bridge NSWindow*)desc->parent_window completionHandler:handler];
        } else {
            [panel beginWithCompletionHandler:handler];
        }
    }
}

_FDLG_PRIVATE void _fdlg_backend_poll(void) {
    // the completion handler is called from the app run loop
}

_FDLG_PRIVATE void _fdlg_backend_setup(void) { }

_FDLG_PRIVATE void _fdlg_backend_shutdown(void) {
    // NOTE: _fdlg.in_shutdown is true, so the completion handler does nothing,
    // also if it is called later (the session counter won't match then)
    if (_fdlg_macos_panel) {
        [_fdlg_macos_panel cancel:nil];
        _FDLG_OBJC_RELEASE(_fdlg_macos_panel);
    }
}

//-- Windows backend -----------------------------------------------------------
#elif defined(_FDLG_WIN32)

#if defined(__cplusplus)
#define _FDLG_COM(obj, method, ...) ((obj)->method(__VA_ARGS__))
#define _FDLG_COM0(obj, method) ((obj)->method())
#define _FDLG_REFID(x) (x)
#define _FDLG_REFPTR(p) (*(p))
#else
#define _FDLG_COM(obj, method, ...) ((obj)->lpVtbl->method((obj), __VA_ARGS__))
#define _FDLG_COM0(obj, method) ((obj)->lpVtbl->method(obj))
#define _FDLG_REFID(x) (&(x))
#define _FDLG_REFPTR(p) (p)
#endif

// local GUIDs, no uuid.lib needed
static const CLSID _fdlg_clsid_file_open_dialog = { 0xdc1c5a9c, 0xe88a, 0x4dde, { 0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7 } };
static const CLSID _fdlg_clsid_file_save_dialog = { 0xc0b4e2f3, 0xba21, 0x4773, { 0x8d, 0xba, 0x33, 0x5e, 0xc9, 0x46, 0xeb, 0x8b } };
static const IID _fdlg_iid_file_dialog = { 0x42f85136, 0xdb7e, 0x439c, { 0x85, 0xf1, 0xe4, 0x07, 0x5d, 0x13, 0x5f, 0xc8 } };
static const IID _fdlg_iid_shell_item = { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } };

_FDLG_PRIVATE DWORD WINAPI _fdlg_win32_thread(LPVOID arg) {
    _fdlg_win32_t* w = (_fdlg_win32_t*)arg;
    const HRESULT hr_init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool is_save = w->save;
    const CLSID* clsid = is_save ? &_fdlg_clsid_file_save_dialog : &_fdlg_clsid_file_open_dialog;
    IFileDialog* dlg = NULL;
    HRESULT hr = CoCreateInstance(_FDLG_REFPTR(clsid), NULL, CLSCTX_INPROC_SERVER, _FDLG_REFID(_fdlg_iid_file_dialog), (void**)&dlg);
    if (SUCCEEDED(hr) && dlg) {
        FILEOPENDIALOGOPTIONS opts = 0;
        _FDLG_COM(dlg, GetOptions, &opts);
        opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST;
        opts |= is_save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST;
        _FDLG_COM(dlg, SetOptions, opts);
        if (is_save && w->name[0]) {
            _FDLG_COM(dlg, SetFileName, w->name);
        }
        if (w->title[0]) {
            _FDLG_COM(dlg, SetTitle, w->title);
        }
        if (w->folder[0]) {
            IShellItem* folder = NULL;
            if (SUCCEEDED(SHCreateItemFromParsingName(w->folder, NULL, _FDLG_REFID(_fdlg_iid_shell_item), (void**)&folder)) && folder) {
                _FDLG_COM(dlg, SetFolder, folder);
                _FDLG_COM0(folder, Release);
            }
        }
        hr = _FDLG_COM(dlg, Show, w->owner);
        if (SUCCEEDED(hr)) {
            IShellItem* item = NULL;
            if (SUCCEEDED(_FDLG_COM(dlg, GetResult, &item)) && item) {
                PWSTR wpath = NULL;
                if (SUCCEEDED(_FDLG_COM(item, GetDisplayName, SIGDN_FILESYSPATH, &wpath)) && wpath) {
                    const size_t len = wcslen(wpath);
                    if (len < FDLG_MAX_PATH_LENGTH) {
                        memcpy(w->result, wpath, (len + 1) * sizeof(wchar_t));
                        w->error = FDLG_ERROR_NONE;
                    } else {
                        w->error = FDLG_ERROR_PATH_TOO_LONG;
                    }
                    CoTaskMemFree(wpath);
                }
                _FDLG_COM0(item, Release);
            }
        } else if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            w->error = FDLG_ERROR_CANCELLED;
        }
        _FDLG_COM0(dlg, Release);
    }
    if (SUCCEEDED(hr_init)) {
        CoUninitialize();
    }
    return 0;
}

_FDLG_PRIVATE void _fdlg_backend_show(const _fdlg_show_t* desc) {
    _fdlg_win32_t* w = &_fdlg.win32;
    assert(w->thread == 0);
    w->save = desc->save;
    w->owner = (HWND)desc->parent_window;
    w->title[0] = w->folder[0] = w->name[0] = w->result[0] = 0;
    if (desc->title && !_fdlg_win32_to_wide(desc->title, w->title, 256)) {
        _FDLG_ERROR(WIN32_TITLE_TOO_LONG);
        _fdlg_dialog_done(FDLG_ERROR_DIALOG_FAILED);
        return;
    }
    bool ok = true;
    if (desc->default_folder && desc->default_folder[0]) {
        // SHCreateItemFromParsingName() only accepts absolute paths with
        // backslashes, GetFullPathNameW() resolves relative paths against the
        // current directory and turns '/' into '\' (io_path is free here)
        ok &= _fdlg_win32_to_wide(desc->default_folder, w->io_path, FDLG_MAX_PATH_LENGTH);
        if (ok) {
            const DWORD len = GetFullPathNameW(w->io_path, FDLG_MAX_PATH_LENGTH, w->folder, NULL);
            ok &= (len < FDLG_MAX_PATH_LENGTH);
            if (len == 0) {
                w->folder[0] = 0;   // invalid path, the dialog opens its default folder
            }
        }
    }
    if (desc->default_name) {
        ok &= _fdlg_win32_to_wide(desc->default_name, w->name, FDLG_MAX_PATH_LENGTH);
    }
    if (!ok) {
        _FDLG_ERROR(PATH_TOO_LONG);
        _fdlg_dialog_done(FDLG_ERROR_PATH_TOO_LONG);
        return;
    }
    w->error = FDLG_ERROR_DIALOG_FAILED;
    w->thread = CreateThread(NULL, 0, _fdlg_win32_thread, w, 0, &w->thread_id);
    if (!w->thread) {
        _FDLG_ERROR(WIN32_CREATE_THREAD_FAILED);
        _fdlg_dialog_done(FDLG_ERROR_DIALOG_FAILED);
    }
}

_FDLG_PRIVATE void _fdlg_backend_poll(void) {
    _fdlg_win32_t* w = &_fdlg.win32;
    if (w->thread && (WaitForSingleObject(w->thread, 0) == WAIT_OBJECT_0)) {
        CloseHandle(w->thread);
        w->thread = 0;
        if (w->error == FDLG_ERROR_NONE) {
            if (_fdlg_win32_from_wide(w->result, _fdlg.op.path, FDLG_MAX_PATH_LENGTH)) {
                _fdlg_dialog_done(FDLG_ERROR_NONE);
            } else {
                _fdlg.op.path[0] = 0;
                _FDLG_ERROR(PATH_TOO_LONG);
                _fdlg_dialog_done(FDLG_ERROR_PATH_TOO_LONG);
            }
        } else {
            _fdlg_dialog_done(w->error);
        }
    }
}

_FDLG_PRIVATE BOOL CALLBACK _fdlg_win32_close_window(HWND hwnd, LPARAM lparam) {
    (void)lparam;
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}

_FDLG_PRIVATE void _fdlg_backend_setup(void) { }

_FDLG_PRIVATE void _fdlg_backend_shutdown(void) {
    _fdlg_win32_t* w = &_fdlg.win32;
    if (w->thread) {
        // close the dialog window(s) of the dialog thread, this cancels the dialog
        EnumThreadWindows(w->thread_id, _fdlg_win32_close_window, 0);
        if (WaitForSingleObject(w->thread, 2000) != WAIT_OBJECT_0) {
            _FDLG_WARN(WIN32_SHUTDOWN_TIMEOUT);
        }
        CloseHandle(w->thread);
        w->thread = 0;
    }
}

//-- Linux backend (zenity or kdialog child process) ----------------------------
#elif defined(_FDLG_LINUX)

// argv builder, the strings are stored zero-separated in _fdlg.lnx.args
// without a default folder, zenity and kdialog start in the folder of the
// last loaded or saved file (unlike the macOS and Windows dialogs they don't
// remember it themselves, and the start path below overrides kdialog's memory)
_FDLG_PRIVATE bool _fdlg_linux_use_last_folder(const _fdlg_show_t* desc) {
    const bool has_folder = desc->default_folder && desc->default_folder[0];
    return !has_folder && (_fdlg.last_path[0] == '/');
}

// the start path for zenity and kdialog: [CWD/]FOLDER/[NAME], always absolute,
// a relative or missing folder is relative to the current directory, a missing
// folder is the folder of the last loaded or saved file if there is one
_FDLG_PRIVATE void _fdlg_linux_start_path(_fdlg_strbuf_t* sb, const _fdlg_show_t* desc) {
    if (_fdlg_linux_use_last_folder(desc)) {
        const char* last_slash = strrchr(_fdlg.last_path, '/');
        for (const char* c = _fdlg.last_path; c <= last_slash; c++) {
            _fdlg_sb_putc(sb, *c);
        }
        if (desc->save && desc->default_name) {
            _fdlg_sb_puts(sb, desc->default_name);
        }
        return;
    }
    const char* folder = desc->default_folder ? desc->default_folder : "";
    if (folder[0] != '/') {
        char cwd[FDLG_MAX_PATH_LENGTH];
        if (getcwd(cwd, sizeof(cwd))) {
            _fdlg_sb_puts(sb, cwd);
            if (cwd[strlen(cwd) - 1] != '/') {
                _fdlg_sb_putc(sb, '/');
            }
        }
    }
    const size_t len = strlen(folder);
    if (len > 0) {
        _fdlg_sb_puts(sb, folder);
        if (folder[len - 1] != '/') {
            _fdlg_sb_putc(sb, '/');
        }
    }
    if (desc->save && desc->default_name) {
        _fdlg_sb_puts(sb, desc->default_name);
    }
}

typedef struct {
    _fdlg_strbuf_t sb;
    int argc;
    size_t offsets[_FDLG_LINUX_MAX_ARGS];
} _fdlg_argv_t;

_FDLG_PRIVATE void _fdlg_arg_begin(_fdlg_argv_t* a) {
    if (a->argc < _FDLG_LINUX_MAX_ARGS) {
        a->offsets[a->argc++] = a->sb.pos;
    } else {
        a->sb.overflow = true;
    }
}

_FDLG_PRIVATE void _fdlg_arg_end(_fdlg_argv_t* a) {
    _fdlg_sb_putc(&a->sb, 0);
}

_FDLG_PRIVATE void _fdlg_arg(_fdlg_argv_t* a, const char* str) {
    _fdlg_arg_begin(a);
    _fdlg_sb_puts(&a->sb, str);
    _fdlg_arg_end(a);
}

// zenity --file-selection [--save --confirm-overwrite] [--title=T]
//        [--filename=DIR/NAME] [--modal --attach=0xXID]
//
// DIR/NAME is made absolute, GTK ignores a relative start folder.
_FDLG_PRIVATE void _fdlg_zenity_args(_fdlg_argv_t* a, const _fdlg_show_t* desc) {
    _fdlg_arg(a, "zenity");
    _fdlg_arg(a, "--file-selection");
    if (desc->save) {
        _fdlg_arg(a, "--save");
        _fdlg_arg(a, "--confirm-overwrite");    // a deprecated no-op in zenity 4 (asks by default)
    }
    if (desc->title) {
        _fdlg_arg_begin(a);
        _fdlg_sb_puts(&a->sb, "--title=");
        _fdlg_sb_puts(&a->sb, desc->title);
        _fdlg_arg_end(a);
    }
    const bool has_name = desc->save && desc->default_name;
    if (desc->default_folder || has_name || _fdlg_linux_use_last_folder(desc)) {
        _fdlg_arg_begin(a);
        _fdlg_sb_puts(&a->sb, "--filename=");
        _fdlg_linux_start_path(&a->sb, desc);
        _fdlg_arg_end(a);
    }
    if (desc->parent_window) {
        // NOTE: --attach needs zenity >= 3.6 (2012)
        char attach[64];
        snprintf(attach, sizeof(attach), "--attach=0x%lx", (unsigned long)(uintptr_t)desc->parent_window);
        _fdlg_arg(a, "--modal");
        _fdlg_arg(a, attach);
    }
}

// kdialog [--title T] [--attach XID] --getopenfilename|--getsavefilename START
//
// START is a directory (or DIR/NAME for save). kdialog parses it with QUrl::fromUserInput(),
// which would turn a relative path like 'shader.glsl' into 'http://shader.glsl', so it
// is always made absolute.
_FDLG_PRIVATE void _fdlg_kdialog_args(_fdlg_argv_t* a, const _fdlg_show_t* desc) {
    _fdlg_arg(a, "kdialog");
    if (desc->title) {
        _fdlg_arg(a, "--title");
        _fdlg_arg(a, desc->title);
    }
    if (desc->parent_window) {
        char xid[32];
        snprintf(xid, sizeof(xid), "%lu", (unsigned long)(uintptr_t)desc->parent_window);
        _fdlg_arg(a, "--attach");
        _fdlg_arg(a, xid);
    }
    _fdlg_arg(a, desc->save ? "--getsavefilename" : "--getopenfilename");
    _fdlg_arg_begin(a);
    _fdlg_linux_start_path(&a->sb, desc);
    _fdlg_arg_end(a);
}

// start the dialog tool with stdout redirected into a pipe, returns false if the
// tool can't be started (not installed), errors which the other tool would run
// into as well end the dialog with FDLG_ERROR_DIALOG_FAILED and return true
_FDLG_PRIVATE bool _fdlg_spawn(const _fdlg_show_t* desc, bool kdialog) {
    _fdlg_linux_t* l = &_fdlg.lnx;
    _fdlg_argv_t a;
    memset(&a, 0, sizeof(a));
    a.sb = _fdlg_sb(l->args, sizeof(l->args));
    if (kdialog) {
        _fdlg_kdialog_args(&a, desc);
    } else {
        _fdlg_zenity_args(&a, desc);
    }
    if (a.sb.overflow) {
        _FDLG_ERROR(LINUX_ARGS_TOO_LONG);
        _fdlg_dialog_done(FDLG_ERROR_DIALOG_FAILED);
        return true;
    }
    for (int i = 0; i < a.argc; i++) {
        l->argv[i] = l->args + a.offsets[i];
    }
    l->argv[a.argc] = 0;

    int fds[2];
    if (0 != pipe(fds)) {
        _fdlg_dialog_done(FDLG_ERROR_DIALOG_FAILED);
        return true;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, fds[0]);
    posix_spawn_file_actions_addclose(&actions, fds[1]);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    // NOTE: posix_spawnp() returns ENOENT if the tool isn't found (glibc >= 2.24, musl)
    const int res = posix_spawnp(&pid, l->argv[0], &actions, 0, (char* const*)l->argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (res != 0) {
        close(fds[0]);
        return false;
    }
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    l->active = true;
    l->pid = pid;
    l->fd = fds[0];
    l->len = 0;
    l->overflow = false;
    return true;
}

_FDLG_PRIVATE void _fdlg_linux_read(void) {
    _fdlg_linux_t* l = &_fdlg.lnx;
    for (;;) {
        char discard[256];
        const size_t space = sizeof(l->out) - 1 - l->len;
        char* dst = (space > 0) ? (l->out + l->len) : discard;
        const size_t dst_size = (space > 0) ? space : sizeof(discard);
        const ssize_t n = read(l->fd, dst, dst_size);
        if (n > 0) {
            if (space > 0) {
                l->len += (size_t)n;
            } else {
                l->overflow = true;
            }
        } else if ((n < 0) && (errno == EINTR)) {
            continue;
        } else {
            break;  // EOF or EAGAIN
        }
    }
    l->out[l->len] = 0;
}

_FDLG_PRIVATE void _fdlg_backend_show(const _fdlg_show_t* desc) {
    // prefer kdialog on KDE, zenity everywhere else
    const char* desktop = getenv("XDG_CURRENT_DESKTOP");
    const bool kde = desktop && strstr(desktop, "KDE");
    if (_fdlg_spawn(desc, kde) || _fdlg_spawn(desc, !kde)) {
        return;
    }
    _FDLG_ERROR(LINUX_NO_DIALOG_TOOL);
    _fdlg_dialog_done(FDLG_ERROR_NOT_SUPPORTED);
}

// zenity and kdialog: exit code 0 and the path on stdout, or exit code 1 for cancel
_FDLG_PRIVATE void _fdlg_backend_poll(void) {
    _fdlg_linux_t* l = &_fdlg.lnx;
    if (!l->active) {
        return;
    }
    _fdlg_linux_read();
    int status = 0;
    const pid_t res = waitpid(l->pid, &status, WNOHANG);
    if (res == 0) {
        return; // still running
    }
    _fdlg_linux_read();
    close(l->fd);
    l->active = false;
    int exit_code = 2;
    if (res == l->pid) {
        if (WIFEXITED(status)) {
            exit_code = WEXITSTATUS(status);
        }
    } else {
        // waitpid() failed (e.g. SIGCHLD is ignored), use the output
        exit_code = (l->len > 0) ? 0 : 1;
    }
    while ((l->len > 0) && ((l->out[l->len - 1] == '\n') || (l->out[l->len - 1] == '\r'))) {
        l->out[--l->len] = 0;
    }
    if ((exit_code == 0) && (l->len > 0)) {
        if (l->overflow) {
            _FDLG_ERROR(PATH_TOO_LONG);
            _fdlg_dialog_done(FDLG_ERROR_PATH_TOO_LONG);
        } else {
            _fdlg_dialog_done_path(l->out);
        }
    } else if (exit_code == 1) {
        _fdlg_dialog_done(FDLG_ERROR_CANCELLED);
    } else {
        _fdlg_dialog_done(FDLG_ERROR_DIALOG_FAILED);
    }
}

_FDLG_PRIVATE void _fdlg_backend_setup(void) { }

_FDLG_PRIVATE void _fdlg_backend_shutdown(void) {
    _fdlg_linux_t* l = &_fdlg.lnx;
    if (!l->active) {
        return;
    }
    // NOTE: don't block in waitpid(), with SIGCHLD set to SIG_IGN it would
    // wait for *all* child processes of the application
    kill(l->pid, SIGTERM);
    for (int i = 0; i < 100; i++) {
        if (waitpid(l->pid, 0, WNOHANG) != 0) {
            break;
        }
        const struct timespec ts = { 0, 10 * 1000 * 1000 };
        nanosleep(&ts, 0);
    }
    close(l->fd);
    l->active = false;
}

//-- Emscripten backend --------------------------------------------------------
#elif defined(_FDLG_EMSCRIPTEN)

#if defined(EM_JS_DEPS)
EM_JS_DEPS(fdlg, "$stringToUTF8,$lengthBytesUTF8,$UTF8ToString")
#endif

#ifdef __cplusplus
extern "C" {
#endif

// called from JS when the dialog has a result, the path was written into _fdlg.op.path
EMSCRIPTEN_KEEPALIVE void _fdlg_emsc_dialog_done(uint32_t session, int error, double file_size) {
    if (!_fdlg.valid || _fdlg.in_shutdown || (session != _fdlg_session) || !_fdlg_dialog_open()) {
        return;
    }
    _fdlg.op.file_size = (uint64_t)file_size;
    _fdlg_dialog_done((fdlg_error_t)error);
}

// called from JS when the async load or save has finished
EMSCRIPTEN_KEEPALIVE void _fdlg_emsc_io_done(uint32_t session, int error, double size) {
    if (!_fdlg.valid || _fdlg.in_shutdown || (session != _fdlg_session) || !_fdlg.op.active || !_fdlg.op.io_pending || _fdlg.op.io_done) {
        return;
    }
    _fdlg.op.error = (fdlg_error_t)error;
    if (error == FDLG_ERROR_NONE) {
        _fdlg.op.size = (size_t)size;
    } else if (error == FDLG_ERROR_BUFFER_TOO_SMALL) {
        _fdlg.op.file_size = (uint64_t)size;
    }
    _fdlg.op.io_done = true;
}

#ifdef __cplusplus
}
#endif

// NOTE: the numeric error codes are the values of fdlg_error_t
// NOTE: all async JS code captures the session counter and checks it against
// Module.fdlg_session before touching the WASM heap or calling into C
EM_JS(void, fdlg_js_setup, (uint32_t session), {
    Module.fdlg_session = session;
    Module.fdlg_file = null;            // the File from the last open dialog
    Module.fdlg_save_handle = null;     // the FileSystemFileHandle from the last save dialog
    Module.fdlg_last_handle = null;     // the FileSystemFileHandle of the last loaded or saved file (if writable)
})

EM_JS(void, fdlg_js_shutdown, (void), {
    Module.fdlg_session = 0;
    if (Module.fdlg_input) {
        Module.fdlg_input.onchange = null;
        Module.fdlg_input.oncancel = null;
        Module.fdlg_input.remove();
        Module.fdlg_input = null;
    }
    Module.fdlg_file = null;
    Module.fdlg_save_handle = null;
    Module.fdlg_last_handle = null;
})

EM_JS(int, fdlg_js_open_dialog, (uint32_t session, char* path_buf, int path_buf_size), {
    if (navigator.userActivation && !navigator.userActivation.isActive) {
        return 3;
    }
    Module.fdlg_file = null;
    let input = Module.fdlg_input;
    if (!input) {
        input = document.createElement('input');
        input.type = 'file';
        input.style.display = 'none';
        document.body.appendChild(input);
        Module.fdlg_input = input;
    }
    input.value = "";   // else selecting the same file again gives no change event
    const buf = Number(path_buf);
    input.onchange = () => {
        if (Module.fdlg_session !== session) {
            return;
        }
        const file = (input.files && (input.files.length > 0)) ? input.files[0] : null;
        if (!file) {
            __fdlg_emsc_dialog_done(session, 1, 0);
        } else if ((lengthBytesUTF8(file.name) + 1) > path_buf_size) {
            __fdlg_emsc_dialog_done(session, 5, 0);
        } else {
            Module.fdlg_file = file;
            stringToUTF8(file.name, buf, path_buf_size);
            __fdlg_emsc_dialog_done(session, 0, file.size);
        }
    };
    input.oncancel = () => {
        if (Module.fdlg_session === session) {
            __fdlg_emsc_dialog_done(session, 1, 0);
        }
    };
    input.click();
    return 0;
})

EM_JS(int, fdlg_js_save_dialog, (uint32_t session, const char* name_cstr, char* path_buf, int path_buf_size), {
    const name = UTF8ToString(Number(name_cstr));
    const buf = Number(path_buf);
    Module.fdlg_save_handle = null;
    const finish = (err, fname) => {
        if (Module.fdlg_session !== session) {
            return;
        }
        if (err === 0) {
            if ((lengthBytesUTF8(fname) + 1) > path_buf_size) {
                err = 5;
            } else {
                stringToUTF8(fname, buf, path_buf_size);
            }
        }
        __fdlg_emsc_dialog_done(session, err, 0);
    };
    // Use the save picker where it exists (Chromium), else (Firefox, Safari),
    // or if the picker can't be shown, the save starts a download: without
    // user activation (a download doesn't need one), or if the picker fails
    // (e.g. SecurityError in a cross-origin iframe). Only a cancel in the
    // picker cancels the save.
    const activated = !navigator.userActivation || navigator.userActivation.isActive;
    if ((typeof window.showSaveFilePicker === 'function') && activated) {
        window.showSaveFilePicker({ suggestedName: name }).then((handle) => {
            if (Module.fdlg_session === session) {
                Module.fdlg_save_handle = handle;
                finish(0, handle.name);
            }
        }).catch((err) => {
            if (err.name === 'AbortError') {
                finish(1, "");
            } else {
                if (err.name !== 'SecurityError') {
                    console.warn('filedialog: showSaveFilePicker() failed with', err);
                }
                finish(0, name);
            }
        });
    } else {
        finish(0, name);
    }
    return 0;
})

// fdlg_save() with 'last_file': use the file handle of the last picker save
// (no dialog), returns 0 if there is none
EM_JS(int, fdlg_js_use_last_file, (char* path_buf, int path_buf_size), {
    const handle = Module.fdlg_last_handle;
    if (!handle || ((lengthBytesUTF8(handle.name) + 1) > path_buf_size)) {
        return 0;
    }
    Module.fdlg_save_handle = handle;
    stringToUTF8(handle.name, Number(path_buf), path_buf_size);
    return 1;
})

EM_JS(void, fdlg_js_load, (uint32_t session, void* buf_ptr, double buf_size), {
    const file = Module.fdlg_file;
    if (!file) {
        __fdlg_emsc_io_done(session, 6, 0);
        return;
    }
    file.arrayBuffer().then((data) => {
        if (Module.fdlg_session !== session) {
            return;
        }
        if (data.byteLength > buf_size) {
            __fdlg_emsc_io_done(session, 7, data.byteLength);
        } else {
            HEAPU8.set(new Uint8Array(data), Number(buf_ptr));
            Module.fdlg_last_handle = null;     // a loaded File can't be written to
            __fdlg_emsc_io_done(session, 0, data.byteLength);
        }
    }).catch((err) => {
        console.error('filedialog: reading', file.name, 'failed with', err);
        if (Module.fdlg_session === session) {
            __fdlg_emsc_io_done(session, 8, 0);
        }
    });
})

EM_JS(void, fdlg_js_save, (uint32_t session, const char* path_cstr, const void* data_ptr, double data_size), {
    const path = UTF8ToString(Number(path_cstr));
    const ptr = Number(data_ptr);
    const bytes = HEAPU8.slice(ptr, ptr + data_size);
    const handle = Module.fdlg_save_handle;
    if (handle) {
        // NOTE: Chromium writes into a temporary '.crswap' file which close()
        // moves over the target, after a failed write() the stream must be
        // aborted, else the temporary file stays until garbage collection
        let stream = null;
        handle.createWritable().then(async (s) => {
            stream = s;
            await s.write(bytes);
            stream = null;      // close() cleans up itself, also when it fails
            await s.close();
        }).then(() => {
            if (Module.fdlg_session === session) {
                Module.fdlg_last_handle = handle;
                __fdlg_emsc_io_done(session, 0, bytes.length);
            }
        }).catch((err) => {
            console.error('filedialog: writing', path, 'failed with', err);
            if (stream) {
                stream.abort().catch(() => {});
            }
            if (Module.fdlg_session === session) {
                __fdlg_emsc_io_done(session, 9, 0);
            }
        });
    } else {
        const url = URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' }));
        const a = document.createElement('a');
        a.href = url;
        a.download = path;
        a.style.display = 'none';
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(() => URL.revokeObjectURL(url), 10000);
        Module.fdlg_last_handle = null;     // a download can't be written to again
        __fdlg_emsc_io_done(session, 0, bytes.length);
    }
})

_FDLG_PRIVATE void _fdlg_backend_show(const _fdlg_show_t* desc) {
    int err = 0;
    if (desc->save) {
        err = fdlg_js_save_dialog(_fdlg_session, desc->default_name ? desc->default_name : "untitled", _fdlg.op.path, FDLG_MAX_PATH_LENGTH);
    } else {
        err = fdlg_js_open_dialog(_fdlg_session, _fdlg.op.path, FDLG_MAX_PATH_LENGTH);
    }
    if (err == FDLG_ERROR_NO_USER_ACTIVATION) {
        _FDLG_ERROR(WEB_NO_USER_ACTIVATION);
    }
    if (err != 0) {
        _fdlg_dialog_done((fdlg_error_t)err);
    }
}

_FDLG_PRIVATE void _fdlg_backend_poll(void) {
    // results come in through _fdlg_emsc_dialog_done() and _fdlg_emsc_io_done()
}

_FDLG_PRIVATE void _fdlg_backend_setup(void) {
    fdlg_js_setup(_fdlg_session);
}

_FDLG_PRIVATE void _fdlg_backend_shutdown(void) {
    fdlg_js_shutdown();
}

//-- dummy backend -------------------------------------------------------------
#else

_FDLG_PRIVATE void _fdlg_backend_show(const _fdlg_show_t* desc) {
    (void)desc;
    _FDLG_ERROR(NOT_SUPPORTED);
    _fdlg_dialog_done(FDLG_ERROR_NOT_SUPPORTED);
}
_FDLG_PRIVATE void _fdlg_backend_poll(void) { }
_FDLG_PRIVATE void _fdlg_backend_setup(void) { }
_FDLG_PRIVATE void _fdlg_backend_shutdown(void) { }

#endif

//-- public API ----------------------------------------------------------------
// Only fdlg_isvalid(), fdlg_busy() and fdlg_bind_buffer() may be called
// inside a callback, everything else is refused (no nested operations,
// no shutdown or setup while the library is in the middle of an operation).
_FDLG_PRIVATE bool _fdlg_check_not_in_callback(void) {
    if (_fdlg.in_callback) {
        _FDLG_ERROR(CALLED_IN_CALLBACK);
        return false;
    }
    return true;
}

void fdlg_setup(const fdlg_desc_t* desc) {
    assert(desc);
    if (!_fdlg_check_not_in_callback()) {
        return;
    }
    assert(!_fdlg.valid);
    memset(&_fdlg, 0, sizeof(_fdlg));
    _fdlg.desc = *desc;
    _fdlg.valid = true;
    _fdlg_session += 1;
    if (_fdlg_session == 0) {
        _fdlg_session = 1;  // 0 means 'no session' on the JS side
    }
    _fdlg_backend_setup();
}

bool fdlg_isvalid(void) {
    return _fdlg.valid;
}

// also true inside the callbacks, the operation ends after the last callback
bool fdlg_busy(void) {
    assert(_fdlg.valid);
    return _fdlg.op.active;
}

_FDLG_PRIVATE bool _fdlg_begin(bool is_save) {
    if (!_fdlg_check_not_in_callback()) {
        return false;
    }
    if (_fdlg.op.active) {
        _FDLG_WARN(BUSY);
        return false;
    }
    memset(&_fdlg.op, 0, sizeof(_fdlg.op));
    _fdlg.op.active = true;
    _fdlg.op.is_save = is_save;
    return true;
}

bool fdlg_load(const fdlg_load_desc_t* desc) {
    assert(_fdlg.valid);
    assert(desc && desc->callback);
    if (!_fdlg_begin(false)) {
        return false;
    }
    _fdlg.op.buffer = desc->buffer;
    _fdlg.op.load_callback = desc->callback;
    _fdlg.op.user_data = desc->user_data;
    _fdlg_show_t show;
    memset(&show, 0, sizeof(show));
    show.title = desc->title;
    show.default_folder = desc->default_folder;
    show.parent_window = desc->parent_window;
    _fdlg_backend_show(&show);
    return true;
}

// fdlg_save() with 'last_file': put the last loaded or saved file into the
// operation, false if there is none (web: no writable file handle)
_FDLG_PRIVATE bool _fdlg_use_last_file(void) {
    #if defined(_FDLG_EMSCRIPTEN)
    return 0 != fdlg_js_use_last_file(_fdlg.op.path, FDLG_MAX_PATH_LENGTH);
    #else
    if (_fdlg.last_path[0] == 0) {
        return false;
    }
    return _fdlg_strcpy(_fdlg.last_path, _fdlg.op.path, sizeof(_fdlg.op.path));
    #endif
}

bool fdlg_save(const fdlg_save_desc_t* desc) {
    assert(_fdlg.valid);
    assert(desc && desc->callback);
    assert(desc->data.ptr || (desc->data.size == 0));
    if (!_fdlg_begin(true)) {
        return false;
    }
    _fdlg.op.data = desc->data;
    _fdlg.op.save_callback = desc->callback;
    _fdlg.op.user_data = desc->user_data;
    _fdlg_show_t show;
    memset(&show, 0, sizeof(show));
    show.save = true;
    show.title = desc->title;
    show.default_folder = desc->default_folder;
    show.default_name = desc->default_name;
    show.parent_window = desc->parent_window;
    if (desc->last_file && _fdlg_use_last_file()) {
        _fdlg_dialog_done(FDLG_ERROR_NONE);     // no dialog, write in the next fdlg_dowork()
    } else {
        _fdlg_backend_show(&show);
    }
    return true;
}

void fdlg_bind_buffer(fdlg_range_t buffer) {
    assert(_fdlg.valid);
    if (!_fdlg.op.active || !_fdlg.op.in_opened_callback) {
        _FDLG_ERROR(BIND_BUFFER_NOT_IN_OPENED_CALLBACK);
        return;
    }
    _fdlg.op.buffer = buffer;
}

// call the last callback and end the operation, the operation ends *after*
// the callback (the callback can't start a new operation)
_FDLG_PRIVATE void _fdlg_finish(fdlg_error_t error, size_t size) {
    const _fdlg_op_t* op = &_fdlg.op;
    const bool failed = (error != FDLG_ERROR_NONE);
    #if !defined(_FDLG_EMSCRIPTEN)
    if (!failed) {
        _fdlg_strcpy(op->path, _fdlg.last_path, sizeof(_fdlg.last_path));
    }
    #endif
    _fdlg.in_callback = true;
    if (op->is_save) {
        fdlg_save_response_t r;
        memset(&r, 0, sizeof(r));
        r.saved = !failed;
        r.failed = failed;
        r.cancelled = (error == FDLG_ERROR_CANCELLED);
        r.error_code = error;
        r.path = op->path;
        r.size = failed ? 0 : size;
        r.user_data = op->user_data;
        op->save_callback(&r);
    } else {
        fdlg_load_response_t r;
        memset(&r, 0, sizeof(r));
        r.loaded = !failed;
        r.finished = true;
        r.failed = failed;
        r.cancelled = (error == FDLG_ERROR_CANCELLED);
        r.error_code = error;
        r.path = op->path;
        r.file_size = op->file_size;
        r.buffer = op->buffer;
        if (!failed) {
            r.data.ptr = op->buffer.ptr;
            r.data.size = size;
        }
        r.user_data = op->user_data;
        op->load_callback(&r);
    }
    _fdlg.in_callback = false;
    memset(&_fdlg.op, 0, sizeof(_fdlg.op));
}

// the dialog has a path, write the data
_FDLG_PRIVATE void _fdlg_start_save(void) {
    _fdlg_op_t* op = &_fdlg.op;
    #if defined(_FDLG_EMSCRIPTEN)
    op->io_pending = true;
    fdlg_js_save(_fdlg_session, op->path, op->data.ptr, (double)op->data.size);
    #else
    const fdlg_error_t err = _fdlg_native_save(op->path, op->data.ptr, op->data.size);
    _fdlg_finish(err, op->data.size);
    #endif
}

// the dialog has a path, get the file size, call the 'opened' callback if
// there's no buffer yet, then load the data
_FDLG_PRIVATE void _fdlg_start_load(void) {
    _fdlg_op_t* op = &_fdlg.op;
    #if !defined(_FDLG_EMSCRIPTEN)
    // on the web, the file size comes with the dialog result
    const fdlg_error_t size_err = _fdlg_native_file_size(op->path, &op->file_size);
    if (size_err != FDLG_ERROR_NONE) {
        _fdlg_finish(size_err, 0);
        return;
    }
    #endif
    if (!op->buffer.ptr) {
        fdlg_load_response_t r;
        memset(&r, 0, sizeof(r));
        r.opened = true;
        r.path = op->path;
        r.file_size = op->file_size;
        r.user_data = op->user_data;
        _fdlg.in_callback = true;
        op->in_opened_callback = true;
        op->load_callback(&r);
        op->in_opened_callback = false;
        _fdlg.in_callback = false;
        if (!op->buffer.ptr && (op->file_size > 0)) {
            _fdlg_finish(FDLG_ERROR_NO_BUFFER, 0);
            return;
        }
    }
    if (op->file_size > (uint64_t)op->buffer.size) {
        _fdlg_finish(FDLG_ERROR_BUFFER_TOO_SMALL, 0);
        return;
    }
    #if defined(_FDLG_EMSCRIPTEN)
    op->io_pending = true;
    fdlg_js_load(_fdlg_session, (void*)op->buffer.ptr, (double)op->buffer.size);
    #else
    // NOTE: the file may have changed since the size check
    uint64_t file_size = 0;
    const fdlg_error_t err = _fdlg_native_load(op->path, (void*)op->buffer.ptr, op->buffer.size, &file_size);
    if (err != FDLG_ERROR_FILE_NOT_FOUND) {
        op->file_size = file_size;
    }
    _fdlg_finish(err, (size_t)file_size);
    #endif
}

void fdlg_dowork(void) {
    if (!_fdlg.valid || !_fdlg_check_not_in_callback()) {
        return;
    }
    _fdlg_backend_poll();
    _fdlg_op_t* op = &_fdlg.op;
    if (!op->active) {
        return;
    }
    if (op->io_pending) {
        if (op->io_done) {
            _fdlg_finish(op->error, op->size);
        }
    } else if (op->dialog_done) {
        if (op->error != FDLG_ERROR_NONE) {
            _fdlg_finish(op->error, 0);
        } else if (op->is_save) {
            _fdlg_start_save();
        } else {
            _fdlg_start_load();
        }
    }
}

void fdlg_shutdown(void) {
    assert(_fdlg.valid);
    if (!_fdlg_check_not_in_callback()) {
        return;
    }
    _fdlg.in_shutdown = true;
    // close the dialog first, late backend results are ignored from here on
    _fdlg_backend_shutdown();
    // the operation in progress gets its last callback (cancelled), so that
    // the user code has a single place to free buffers and user data
    if (_fdlg.op.active) {
        _fdlg_finish(FDLG_ERROR_CANCELLED, 0);
    }
    memset(&_fdlg, 0, sizeof(_fdlg));
}
