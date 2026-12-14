#pragma once
/*
    filedialog.h -- cross-platform native file dialogs with file load and save

    LLM MAINTAINED

    OVERVIEW
    ========
    Two async operations, each shows a native file dialog and then does the
    file I/O:

    - fdlg_load():  the user selects a file, which is loaded into a buffer
    - fdlg_save():  the user selects a file name, the data is written to it

    Callbacks are only ever called from inside fdlg_dowork() (and from
    inside fdlg_shutdown(), see below), on the thread which calls
    fdlg_dowork() (call it once per frame on the main thread).

    Only one operation can be in progress at a time, fdlg_load() and
    fdlg_save() return false (and don't call the callback) if another
    operation is in progress (see fdlg_busy()). The operation ends *after*
    its last callback returns.

    Inside a callback, only fdlg_isvalid(), fdlg_busy() (always true there)
    and fdlg_bind_buffer() may be called. All other functions log an error
    (CALLED_IN_CALLBACK) and do nothing (fdlg_load()/fdlg_save() return
    false). To start the next operation after the last callback, set a flag
    in the callback and call fdlg_load()/fdlg_save() outside of it.

    Every operation which was started (fdlg_load()/fdlg_save() returned
    true) gets exactly one last callback (load: 'finished'), also when
    fdlg_shutdown() is called while it is in progress: fdlg_shutdown()
    closes the dialog and calls the last callback with 'cancelled' from
    inside fdlg_shutdown(). So the last callback is the one place to free
    buffers and user data.

    RESPONSE FLAGS
    ==============
    Like sokol_fetch.h, the response has shortcut flags in addition to the
    error code:

    - opened:    (load only) the user selected a file, file_size is valid, a
                 buffer can be bound with fdlg_bind_buffer() (see below)
    - loaded:    (load only) the data is in the buffer
    - saved:     (save only) the data was written
    - finished:  (load only) the last callback of this operation (the
                 save callback is always the last and only callback)
    - failed:    the operation failed, see error_code (also when cancelled)
    - cancelled: the user cancelled the dialog, or fdlg_shutdown() ended the
                 operation (always set together with 'failed')

    LOADING
    =======
    The load buffer can be provided in fdlg_load_desc_t.buffer. Usually the
    file size is unknown before the dialog, so without a buffer in the desc,
    the callback is called first with 'opened' set, and the buffer can be
    bound with fdlg_bind_buffer() inside this callback:

        static void load_cb(const fdlg_load_response_t* r) {
            if (r->opened) {
                // the file size is known, bind a buffer of the right size
                fdlg_bind_buffer((fdlg_range_t){ .ptr = malloc(r->file_size), .size = r->file_size });
            } else if (r->loaded) {
                use_data(r->path, r->data.ptr, r->data.size);
            }
            if (r->finished) {
                free((void*)r->buffer.ptr);     // buffer.ptr is null if no buffer was bound
            }
        }

        fdlg_load(&(fdlg_load_desc_t){ .callback = load_cb });

    Not binding a buffer for a non-empty file fails the operation with
    FDLG_ERROR_NO_BUFFER (this is also the way to refuse a file, for
    instance when it is too big). An empty file loads without a buffer
    (data.size is 0). A buffer which is smaller than the file fails with
    FDLG_ERROR_BUFFER_TOO_SMALL (file_size is valid then).

    The buffer must stay valid until the callback with 'finished' is called.

    SAVING
    ======
        static void save_cb(const fdlg_save_response_t* r) {
            if (r->saved) {
                // r->path is the selected file
            }
            free((void*)r->user_data);  // the data must be valid until here
        }

        char* text = strdup(get_text());
        fdlg_save(&(fdlg_save_desc_t){
            .default_name = "untitled.txt",
            .data = { .ptr = text, .size = strlen(text) },
            .callback = save_cb,
            .user_data = text,
        });

    The data is *not* copied, it must stay valid until the save callback is
    called. The file is written exactly with the name the user selected
    (no file extension is added). The native dialogs ask before an existing
    file is overwritten.

    Quick-save ('Save' after a 'Save As' or a load): with 'last_file = true',
    fdlg_save() writes to the last successfully loaded or saved file without
    a dialog and without asking before overwriting. If there is no last file
    yet, the save dialog is shown as usual, so the same call works for the
    first 'Save' too. The last file is only remembered while the library is
    set up (fdlg_shutdown() forgets it). Web: only a file which was saved
    with the save picker (Chromium) can be written again, after a load, a
    download, or in browsers without the picker, 'last_file' shows the
    picker or starts a download as usual.

    PLATFORMS
    =========
    - macOS:  NSOpenPanel / NSSavePanel (a sheet if a parent window is
              given). Compile as Objective-C.
    - Windows: IFileOpenDialog / IFileSaveDialog in a worker thread (the
              frame callback continues while the dialog is open). Links
              ole32, shell32 and user32: automatic with MSVC and clang-cl
              (#pragma comment), with MinGW add -lole32 -lshell32 -luser32.
    - Linux:  runs 'zenity' (GTK) or 'kdialog' (KDE) as a child process
              and reads the path from its stdout. kdialog is tried first if
              XDG_CURRENT_DESKTOP contains 'KDE', else zenity first. If neither
              is installed, the operation fails with FDLG_ERROR_NOT_SUPPORTED.
              No build or link dependencies. Doesn't work inside a Flatpak or
              Snap sandbox (that would need the XDG desktop portal).
    - Web:    load: a hidden <input type="file">. Save: showSaveFilePicker()
              where it exists (Chromium), else a download (without overwrite
              question, the browser decides where the file goes). The 'path'
              is only the file name.
              fdlg_load() must be called from an input event, or shortly
              after one (browser 'user activation'), else it fails with
              FDLG_ERROR_NO_USER_ACTIVATION. Browsers without
              navigator.userActivation (Firefox before 120) can't be checked:
              there the browser silently ignores a load outside an input
              event, and the operation stays busy until fdlg_shutdown().
              fdlg_save() without user activation, or where the picker isn't
              allowed (cross-origin iframe), starts a download instead.
    - others: fail with FDLG_ERROR_NOT_SUPPORTED.

    File I/O on native platforms is synchronous inside fdlg_dowork().

    FOLDERS: without a 'default_folder', the dialogs start in the folder
    they remember: macOS and Windows remember the last folder per app (also
    across restarts), on Linux (zenity, kdialog) the dialog starts in the
    folder of the last loaded or saved file of this run (else the current
    directory). A 'default_folder' always wins.

    The parent window is optional: NSWindow* on macOS, HWND on Windows,
    the X11 Window (cast to a pointer) on Linux, ignored on the web. With
    sokol_app.h: sapp_macos_get_window(), sapp_win32_get_hwnd(),
    sapp_x11_get_window().
*/
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FDLG_MAX_PATH_LENGTH (4096) // in bytes, including the terminating zero

typedef struct fdlg_range_t {
    const void* ptr;
    size_t size;
} fdlg_range_t;

#if defined(__cplusplus)
#define FDLG_RANGE(x) fdlg_range_t{ &x, sizeof(x) }
#else
#define FDLG_RANGE(x) (fdlg_range_t){ &x, sizeof(x) }
#endif

// NOTE: the numeric values are used in the Emscripten JS code
typedef enum fdlg_error_t {
    FDLG_ERROR_NONE = 0,
    FDLG_ERROR_CANCELLED = 1,               // the user cancelled the dialog, or fdlg_shutdown()
    FDLG_ERROR_NOT_SUPPORTED = 2,           // no file dialog on this platform
    FDLG_ERROR_NO_USER_ACTIVATION = 3,      // web load: not called from an input event
    FDLG_ERROR_DIALOG_FAILED = 4,           // the dialog could not be shown (see log)
    FDLG_ERROR_PATH_TOO_LONG = 5,           // see FDLG_MAX_PATH_LENGTH
    FDLG_ERROR_FILE_NOT_FOUND = 6,          // load: the selected file doesn't exist
    FDLG_ERROR_BUFFER_TOO_SMALL = 7,        // load: buffer too small, file_size is valid
    FDLG_ERROR_READ_FAILED = 8,             // load: no access, not a regular file (FIFO, device), read error
    FDLG_ERROR_WRITE_FAILED = 9,            // save: can't create or write the file, not a regular file
    FDLG_ERROR_NO_BUFFER = 10,              // load: no buffer bound in the 'opened' callback
    _FDLG_ERROR_FORCE_U32 = 0x7FFFFFFF
} fdlg_error_t;

typedef struct fdlg_load_response_t {
    bool opened;                // file selected, file_size is valid, call fdlg_bind_buffer() now
                                // (only if fdlg_load_desc_t.buffer is empty)
    bool loaded;                // the data is loaded (always set together with 'finished')
    bool finished;              // the last callback of this operation
    bool failed;                // error_code != FDLG_ERROR_NONE (always set together with 'finished')
    bool cancelled;             // dialog cancelled or fdlg_shutdown() (always set together with 'failed')
    fdlg_error_t error_code;
    const char* path;           // UTF-8 path (web: file name), only valid inside the callback
    uint64_t file_size;         // valid from 'opened' on, also for FDLG_ERROR_BUFFER_TOO_SMALL
    fdlg_range_t data;          // the loaded data (data.ptr == buffer.ptr)
    fdlg_range_t buffer;        // the buffer from the desc or fdlg_bind_buffer()
    void* user_data;
} fdlg_load_response_t;

typedef struct fdlg_load_desc_t {
    const char* title;          // optional
    const char* default_folder; // optional, absolute or relative to the current directory (ignored on the web), see FOLDERS
    const void* parent_window;  // optional: NSWindow*, HWND or X11 Window
    fdlg_range_t buffer;        // optional, else bind a buffer in the 'opened' callback
                                // must stay valid until the 'finished' callback
    void (*callback)(const fdlg_load_response_t* response);    // required
    void* user_data;            // optional
} fdlg_load_desc_t;

typedef struct fdlg_save_response_t {
    bool saved;                 // the data was written
    bool failed;                // error_code != FDLG_ERROR_NONE (also when cancelled)
    bool cancelled;             // dialog cancelled or fdlg_shutdown() (always set together with 'failed')
    fdlg_error_t error_code;
    const char* path;           // UTF-8 path (web: file name), only valid inside the callback
    size_t size;                // number of bytes written
    void* user_data;
} fdlg_save_response_t;

typedef struct fdlg_save_desc_t {
    const char* title;          // optional
    const char* default_folder; // optional, absolute or relative to the current directory (ignored on the web), see FOLDERS
    const char* default_name;   // optional (web: the suggested or download name, default 'untitled')
    const void* parent_window;  // optional: NSWindow*, HWND or X11 Window
    bool last_file;             // quick-save: no dialog if there is a last loaded/saved file (see SAVING)
    fdlg_range_t data;          // must stay valid until the callback is called
    void (*callback)(const fdlg_save_response_t* response);    // required
    void* user_data;            // optional
} fdlg_save_desc_t;

// log items, the logger has the same signature as sokol_log.h's slog_func
#define FDLG_LOG_ITEMS \
    _FDLG_LOGITEM_XMACRO(OK, "Ok") \
    _FDLG_LOGITEM_XMACRO(BUSY, "fdlg_load()/fdlg_save(): another operation is in progress") \
    _FDLG_LOGITEM_XMACRO(CALLED_IN_CALLBACK, "only fdlg_isvalid(), fdlg_busy() and fdlg_bind_buffer() may be called inside a callback") \
    _FDLG_LOGITEM_XMACRO(BIND_BUFFER_NOT_IN_OPENED_CALLBACK, "fdlg_bind_buffer() must be called inside the 'opened' load callback") \
    _FDLG_LOGITEM_XMACRO(PATH_TOO_LONG, "path is too long (see FDLG_MAX_PATH_LENGTH)") \
    _FDLG_LOGITEM_XMACRO(NOT_SUPPORTED, "file dialogs are not supported on this platform") \
    _FDLG_LOGITEM_XMACRO(WEB_NO_USER_ACTIVATION, "fdlg_load() must be called from (or shortly after) an input event on the web") \
    _FDLG_LOGITEM_XMACRO(WIN32_TITLE_TOO_LONG, "dialog title too long (max 255 UTF-16 code units)") \
    _FDLG_LOGITEM_XMACRO(WIN32_CREATE_THREAD_FAILED, "CreateThread() for the dialog thread failed") \
    _FDLG_LOGITEM_XMACRO(WIN32_SHUTDOWN_TIMEOUT, "dialog thread did not end in fdlg_shutdown()") \
    _FDLG_LOGITEM_XMACRO(LINUX_ARGS_TOO_LONG, "zenity/kdialog command line too long (title or default path)") \
    _FDLG_LOGITEM_XMACRO(LINUX_NO_DIALOG_TOOL, "neither zenity nor kdialog could be started") \

#define _FDLG_LOGITEM_XMACRO(item,msg) FDLG_LOGITEM_##item,
typedef enum fdlg_log_item_t {
    FDLG_LOG_ITEMS
} fdlg_log_item_t;
#undef _FDLG_LOGITEM_XMACRO

typedef struct fdlg_logger_t {
    void (*func)(
        const char* tag,                // always "fdlg"
        uint32_t log_level,             // 0=panic, 1=error, 2=warning, 3=info
        uint32_t log_item_id,           // FDLG_LOGITEM_*
        const char* message_or_null,
        uint32_t line_nr,
        const char* filename_or_null,
        void* user_data);
    void* user_data;
} fdlg_logger_t;

typedef struct fdlg_desc_t {
    fdlg_logger_t logger;
} fdlg_desc_t;

void fdlg_setup(const fdlg_desc_t* desc);
void fdlg_shutdown(void);   // closes an open dialog, calls the last callback with 'cancelled'
bool fdlg_isvalid(void);
void fdlg_dowork(void);     // call once per frame, calls the callbacks
bool fdlg_load(const fdlg_load_desc_t* desc);   // false if an operation is in progress
bool fdlg_save(const fdlg_save_desc_t* desc);   // false if an operation is in progress
bool fdlg_busy(void);       // true while an operation is in progress (also inside its callbacks)
void fdlg_bind_buffer(fdlg_range_t buffer);     // only inside the 'opened' load callback

#ifdef __cplusplus
} // extern "C"
#endif
