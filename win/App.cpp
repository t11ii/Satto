#include "Satto.h"
#include <windowsx.h>
#include <shellapi.h>
#include <ole2.h>
#include <thread>
#include <dwmapi.h>

namespace satto {
constexpr UINT trayEvent = WM_APP + 1, encoded = WM_APP + 2, endTyping = WM_APP + 3;
constexpr UINT captureTimer = 1;
constexpr int capture = 100, demo = 101, paste = 102, quit = 103, keyBase = 120;
static constexpr wchar_t settings[] = L"Software\\Satto";
static constexpr struct Binding {
    DWORD mods;
    UINT vk;
    const wchar_t *name;
} keys[] = {{MOD_CONTROL | MOD_SHIFT, '2', L"Ctrl + Shift + 2"},
            {MOD_CONTROL | MOD_ALT, '2', L"Ctrl + Alt + 2"},
            {MOD_CONTROL | MOD_SHIFT, VK_F2, L"Ctrl + Shift + F2"},
            {0, 0, L"なし"}};
static DWORD pref(const wchar_t *key, DWORD fallback) {
    DWORD value = 0, size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, settings, key, RRF_RT_REG_DWORD, nullptr, &value, &size) !=
        ERROR_SUCCESS)
        return fallback;
    return value;
}
static void setPref(const wchar_t *key, DWORD v) {
    RegSetKeyValueW(HKEY_CURRENT_USER, settings, key, REG_DWORD, &v, sizeof v);
}
static bool pressed(int vk) {
    return (GetKeyState(vk) & 0x8000) != 0;
}
static RECT monitorRect() {
    POINT pt{};
    GetCursorPos(&pt);
    MONITORINFO info{};
    info.cbSize = sizeof info;
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcMonitor;
}

struct App {
    HWND win{}, previous{}, input{};
    HFONT font{};
    WNDPROC oldEdit{};
    bool composing = false, modal = false, pending = false, testing = false;
    int binding = 3;
    const UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW tray{};
    std::unique_ptr<Canvas> canvas;
    EdPoint textPoint{};
    RECT screen{};
    double zoom = 1.;
    std::thread worker;
    std::unique_ptr<Picture> result;
    int destination = None;

    void repaint() { InvalidateRect(win, nullptr, FALSE); }
    void warn(const wchar_t *message) const {
        if (!testing)
            MessageBoxW(win, message, L"Satto", MB_OK | MB_ICONWARNING);
    }
    bool shortcut(int index) {
        if (binding == index)
            return true;
        const auto &key = keys[index];
        // Reserve the new binding first. A conflict must not lose the old binding.
        if (key.vk && !RegisterHotKey(win, keyBase + index, key.mods | MOD_NOREPEAT, key.vk))
            return false;
        if (keys[binding].vk)
            UnregisterHotKey(win, keyBase + binding);
        binding = index;
        return true;
    }
    void installTray() {
        tray.cbSize = sizeof tray;
        tray.hWnd = win;
        tray.uID = 1;
        tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        tray.uCallbackMessage = trayEvent;
        tray.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        swprintf(tray.szTip, std::size(tray.szTip), L"Satto   %ls", keys[binding].name);
        if (!Shell_NotifyIconW(NIM_ADD, &tray))
            Shell_NotifyIconW(NIM_MODIFY, &tray);
    }
    void init() {
        if (!shortcut(int(std::min(pref(L"Shortcut", 0), 3ul))))
            warn(L"撮影キーはほかのアプリが使用中です。トレイのSattoを右クリックし、別のキーを選んでくださ"
                 L"い。");
        installTray();
    }
    void menu() {
        auto before = GetForegroundWindow();
        HMENU m = CreatePopupMenu(), sub = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, capture, L"範囲を撮る");
        AppendMenuW(m, MF_STRING, paste, L"クリップボードの画像を編集");
        AppendMenuW(m, MF_STRING, demo, L"サンプルで試す");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 4; ++i)
            AppendMenuW(sub, MF_STRING | (binding == i ? MF_CHECKED : 0), keyBase + i, keys[i].name);
        AppendMenuW(m, MF_POPUP, UINT_PTR(sub), L"撮影ショートカット");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, quit, L"Sattoを終了");
        SetMenuDefaultItem(m, capture, FALSE);
        POINT p{};
        GetCursorPos(&p);
        modal = true;
        SetForegroundWindow(win);
        UINT id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, win, nullptr);
        DestroyMenu(m);
        PostMessageW(win, WM_NULL, 0, 0);
        modal = false;
        if (id == quit) {
            DestroyWindow(win);
            return;
        }
        if (id >= keyBase && id < keyBase + 4) {
            if (shortcut(int(id) - keyBase)) {
                setPref(L"Shortcut", binding);
                installTray();
            } else
                warn(L"そのキーは使用中です。別のキーを選んでください。");
        } else if (id) {
            previous = before;
            if (id == capture)
                queueCapture();
            else
                start(id);
        }
    }
    void queueCapture() {
        if (pending || canvas || modal)
            return;
        // The shell popup has to leave the desktop before the single BitBlt.
        pending = SetTimer(win, captureTimer, 100, nullptr) != 0;
        if (!pending)
            start(capture);
    }
    void start(UINT source) {
        if (canvas || modal || pending)
            return;
        screen = monitorRect();
        int w = screen.right - screen.left, h = screen.bottom - screen.top;
        Image image;
        if (source == capture) {
            HDC desktop = GetDC(nullptr);
            image = snapshot(desktop, screen);
            if (desktop)
                ReleaseDC(nullptr, desktop);
        } else if (source == demo)
            image = sample(w, h);
        else
            image = fromClipboard(win);
        if (!image) {
            warn(source == paste
                     ? L"クリップボードから画像を読み込めませんでした。"
                     : L"画像を取得できませんでした。画面の状態を確認してもう一度お試しください。");
            return;
        }
        // Fit clipboard images for display only. Output stays at native resolution.
        zoom = std::min({1., double(w) / image->w, double(h) / image->h});
        int width = std::max(1, int(std::lround(image->w * zoom)));
        int height = std::max(1, int(std::lround(image->h * zoom)));
        SetWindowPos(win, HWND_TOPMOST, screen.left + (w - width) / 2, screen.top + (h - height) / 2, width,
                     height, SWP_NOACTIVATE);
        double dpi = std::max(96u, GetDpiForWindow(win)) / 96.;
        canvas = std::make_unique<Canvas>(std::move(image), dpi / zoom, source == paste);
        if (!canvas->frame.ok()) {
            canvas.reset();
            warn(L"編集用のメモリが不足しています。");
            return;
        }
        ed_style(canvas->doc, pref(L"Color", 0), pref(L"Width", 4));
        repaint();
        ShowWindow(win, SW_SHOW);
        SetForegroundWindow(win);
        SetFocus(win);
        UpdateWindow(win);
    }
    void close(bool restore = true) {
        if (input)
            finishText(false);
        if (GetCapture() == win)
            ReleaseCapture();
        destination = None;
        ShowWindow(win, SW_HIDE);
        canvas.reset();
        if (restore && previous && previous != win && IsWindow(previous))
            SetForegroundWindow(previous);
        previous = nullptr;
    }
    void paint() {
        PAINTSTRUCT ps{};
        HDC screenDC = BeginPaint(win, &ps);
        if (canvas && !IsRectEmpty(&ps.rcPaint)) {
            auto &c = *canvas;
            auto r = ps.rcPaint;
            if (zoom == 1.) {
                RECT clip{}, bounds = c.bounds();
                if (IntersectRect(&clip, &r, &bounds)) {
                    c.render(clip, true);
                    BitBlt(screenDC, clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top,
                           c.frame.dc, clip.left, clip.top, SRCCOPY);
                }
            } else {
                c.render(c.bounds(), true);
                GetClientRect(win, &r);
                SetStretchBltMode(screenDC, HALFTONE);
                SetBrushOrgEx(screenDC, 0, 0, nullptr);
                StretchBlt(screenDC, 0, 0, r.right, r.bottom, c.frame.dc, 0, 0, c.frame.w, c.frame.h,
                           SRCCOPY);
            }
        }
        EndPaint(win, &ps);
    }
    void styles(int which) {
        auto v = ed_view(canvas->doc);
        HMENU m = CreatePopupMenu();
        static const wchar_t *colors[] = {L"赤", L"青", L"緑", L"オレンジ", L"黒", L"白"};
        static const int widths[] = {2, 4, 6, 8, 10};
        bool color = which == Ink;
        for (int i = 0; i < (color ? 6 : 5); ++i) {
            bool check = color ? (v.color == unsigned(i)) : (v.width == widths[i]);
            std::wstring label = color ? std::wstring(colors[i]) : std::to_wstring(widths[i]) + L" px";
            AppendMenuW(m, MF_STRING | (check ? MF_CHECKED : 0), i + 1, label.c_str());
        }
        POINT p{};
        GetCursorPos(&p);
        modal = true;
        int choice = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, win, nullptr) - 1;
        modal = false;
        DestroyMenu(m);
        if (choice >= 0 && canvas) {
            unsigned value = color ? unsigned(choice) : v.color;
            DWORD width = color ? DWORD(v.width) : widths[choice];
            ed_style(canvas->doc, value, width);
            setPref(L"Color", value);
            setPref(L"Width", width);
        }
    }
    static LRESULT CALLBACK editProc(HWND edit, UINT msg, WPARAM w, LPARAM l) {
        auto app = reinterpret_cast<App *>(GetWindowLongPtrW(edit, GWLP_USERDATA));
        if (msg == WM_IME_STARTCOMPOSITION)
            app->composing = true;
        if (msg == WM_IME_ENDCOMPOSITION)
            app->composing = false;
        if (msg == WM_KEYDOWN && !app->composing &&
            (w == VK_ESCAPE || (w == VK_RETURN && !pressed(VK_SHIFT)))) {
            PostMessageW(app->win, endTyping, w == VK_RETURN, reinterpret_cast<LPARAM>(edit));
            return 0;
        }
        if (msg == WM_CHAR && !app->composing && (w == VK_ESCAPE || (w == VK_RETURN && !pressed(VK_SHIFT))))
            return 0;
        return CallWindowProcW(app->oldEdit, edit, msg, w, l);
    }
    void type(EdPoint point) {
        textPoint = point;
        auto v = ed_view(canvas->doc);
        RECT r{};
        GetClientRect(win, &r);
        double s = canvas->scale * zoom;
        int width = std::min(int(430 * s), int(r.right)), height = std::min(int(116 * s), int(r.bottom));
        int x = std::clamp(int(point.x * s) - 3, 0, int(r.right) - width);
        int y = std::clamp(int(point.y * s) - 3, 0, int(r.bottom) - height);
        input = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
                                    ES_WANTRETURN,
                                x, y, width, height, win, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!input)
            return;
        canvas->typing = true;
        composing = false;
        font = CreateFontW(-int((12 + 3 * v.width) * s), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, L"Yu Gothic UI");
        SendMessageW(input, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(input, EM_SETLIMITTEXT, 8192, 0);
        SetWindowLongPtrW(input, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        oldEdit = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(input, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editProc)));
        SetFocus(input);
        repaint();
    }
    void finishText(bool commit) {
        if (!input)
            return;
        int n = GetWindowTextLengthW(input);
        if (commit && n > 0) {
            std::wstring text(n + 1, L'\0');
            GetWindowTextW(input, text.data(), n + 1);
            text.resize(n);
            auto size = measure(text, ed_view(canvas->doc).width);
            int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), n, nullptr, 0, nullptr, nullptr);
            std::string utf8(count, '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.data(), n, utf8.data(), count, nullptr, nullptr);
            ed_text(canvas->doc, textPoint, size, utf8.c_str());
        }
        DestroyWindow(input);
        input = nullptr;
        DeleteObject(font);
        font = nullptr;
        canvas->typing = false;
        SetFocus(win);
        repaint();
    }

    void output(int action) {
        if (worker.joinable() || canvas->working || input)
            return;
        auto pic = canvas->compose();
        if (!pic)
            return;
        canvas->working = true;
        repaint();
        if (action == Grip) {
            modal = true;
            bool dropped = pic->encode() && dragPNG(win, std::move(pic));
            modal = false;
            if (dropped)
                close(false);
            else {
                canvas->working = false;
                repaint();
            }
            return;
        }
        result = std::move(pic);
        destination = action;
        // Only the worker accesses result until the UI has joined it. Esc can
        // discard the destination while encoding, before the clipboard is opened.
        worker = std::thread([this] {
            result->encode();
            PostMessageW(win, encoded, 0, 0);
        });
    }
    void ready() {
        if (!worker.joinable())
            return;
        worker.join();
        auto pic = std::move(result);
        int action = destination;
        destination = None;
        if (action == None || !canvas)
            return;
        modal = true;
        bool ok = false;
        if (pic->png.empty())
            warn(L"PNGを書き出せませんでした。");
        else if (action == Save)
            ok = savePNG(win, *pic);
        else {
            ok = toClipboard(win, *pic);
            if (!ok)
                warn(L"クリップボードにコピーできませんでした。もう一度お試しください。");
        }
        modal = false;
        if (ok)
            close();
        else {
            canvas->working = false;
            SetFocus(win);
            repaint();
        }
    }
    void cancel() {
        if (input) {
            finishText(false);
            return;
        }
        if (canvas->working) {
            destination = None;
            canvas->working = false;
            repaint();
            return;
        }
        if (ed_escape(canvas->doc)) {
            if (GetCapture() == win)
                ReleaseCapture();
            repaint();
        } else
            close();
    }
    void action(int id) {
        if (ed_view(canvas->doc).busy)
            return;
        if (id >= Select && id <= Black)
            ed_tool(canvas->doc, id);
        else
            switch (id) {
            case Ink:
            case Weight:
                styles(id);
                break;
            case Undo:
            case Redo:
                ed_history(canvas->doc, id == Redo);
                break;
            case Grip:
            case Copy:
            case Save:
                output(id);
                break;
            case Close:
                close();
                break;
            }
        if (canvas) {
            canvas->hover = None;
            repaint();
        }
    }
    void keyboard(UINT vk) {
        if (vk == VK_ESCAPE) {
            cancel();
            return;
        }
        if (canvas->working || input)
            return;
        auto doc = canvas->doc;
        bool shift = pressed(VK_SHIFT);
        if (pressed(VK_CONTROL)) {
            if (vk == 'Z' || vk == 'Y')
                ed_history(doc, shift || vk == 'Y');
            else if (vk == 'A')
                ed_full(doc);
            else if (vk == 'C' || vk == 'S')
                output(vk == 'C' ? Copy : Save);
        } else if (vk == VK_RETURN)
            output(Copy);
        else if (vk == VK_DELETE || vk == VK_BACK)
            ed_delete(doc);
        else if (vk >= VK_LEFT && vk <= VK_DOWN) {
            EdPoint delta{double((vk == VK_RIGHT) - (vk == VK_LEFT)),
                          double((vk == VK_DOWN) - (vk == VK_UP))};
            ed_nudge(doc, delta, shift);
        } else if (vk == VK_TAB)
            ed_tool(doc, (ed_view(doc).tool + (shift ? 7 : 1)) % 8);
        else if (vk == VK_SPACE)
            canvas->flipped = !canvas->flipped;
        else if (vk == 'H')
            canvas->hidden = !canvas->hidden;
        else {
            const char *tools = "VAROTPXB";
            for (unsigned i = 0; i < 8; ++i)
                if (vk == unsigned(tools[i]))
                    ed_tool(doc, i);
        }
        if (GetCapture() == win && !ed_view(doc).busy)
            ReleaseCapture();
        repaint();
    }
    EdPoint pointer(LPARAM l) const {
        double k = canvas->scale * zoom;
        return {GET_X_LPARAM(l) / k, GET_Y_LPARAM(l) / k};
    }
    void mouse(UINT msg, WPARAM buttons, LPARAM l) {
        auto &c = *canvas;
        auto point = pointer(l);
        if (msg == WM_LBUTTONDOWN) {
            if (input) {
                if (!composing)
                    finishText(true);
                return;
            }
            int button = c.hit(point);
            if (button != None) {
                if (button == Grip) {
                    POINT p{};
                    GetCursorPos(&p);
                    if (!DragDetect(win, p))
                        return;
                }
                action(button);
                return;
            }
            if (ed_begin(c.doc, point))
                type(point);
            else if (ed_view(c.doc).busy && !testing)
                SetCapture(win);
            c.hover = None;
            repaint();
        } else if (ed_view(c.doc).busy) {
            if (msg == WM_LBUTTONUP) {
                ed_end(c.doc, point, (buttons & MK_SHIFT) != 0);
                if (GetCapture() == win)
                    ReleaseCapture();
                repaint();
            } else if (msg == WM_MOUSEMOVE) {
                auto old = c.dirty();
                ed_update(c.doc, point, (buttons & MK_SHIFT) != 0);
                auto next = c.dirty();
                RECT dirty{};
                UnionRect(&dirty, &old, &next);
                InvalidateRect(win, zoom == 1. ? &dirty : nullptr, FALSE);
            }
        } else if (msg == WM_MOUSEMOVE) {
            int hover = c.hit(point);
            if (hover != c.hover) {
                c.hover = hover;
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, win, 0};
                TrackMouseEvent(&track);
                repaint();
            }
        }
    }
    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (msg == taskbar && !testing) {
            installTray();
            return 0;
        }
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            paint();
            return 0;
        case WM_DESTROY:
            if (worker.joinable())
                worker.join();
            if (!testing) {
                shortcut(3);
                Shell_NotifyIconW(NIM_DELETE, &tray);
            }
            PostQuitMessage(0);
            return 0;
        case WM_CLOSE:
            if (!modal) {
                if (canvas)
                    close();
                else
                    DestroyWindow(win);
            }
            return 0;
        case WM_DISPLAYCHANGE:
            if (canvas && !modal)
                close();
            return 0;
        case WM_HOTKEY:
            if (!modal && !canvas && !pending && keys[binding].vk && int(w) == keyBase + binding) {
                previous = GetForegroundWindow();
                start(capture);
            }
            return 0;
        case trayEvent:
            if (canvas || pending || modal)
                return 0;
            if (l == WM_RBUTTONUP)
                menu();
            else if (l == WM_LBUTTONUP) {
                previous = GetForegroundWindow();
                queueCapture();
            }
            return 0;
        case WM_TIMER:
            if (w == captureTimer && pending) {
                KillTimer(win, captureTimer);
                pending = false;
                start(capture);
            }
            return 0;
        case encoded:
            ready();
            return 0;
        case endTyping:
            if (input && input == reinterpret_cast<HWND>(l))
                finishText(w != 0);
            return 0;
        }
        if (canvas && !modal) {
            switch (msg) {
            case WM_SETCURSOR:
                if (LOWORD(l) == HTCLIENT) {
                    auto v = ed_view(canvas->doc);
                    LPCWSTR cursor = canvas->working         ? IDC_WAIT
                                     : canvas->hover != None ? IDC_HAND
                                     : !selected(v)          ? IDC_CROSS
                                     : v.tool == Select      ? IDC_ARROW
                                     : v.tool == TextTool    ? IDC_IBEAM
                                                             : IDC_CROSS;
                    SetCursor(LoadCursorW(nullptr, cursor));
                    return TRUE;
                }
                break;
            case WM_KEYDOWN:
                if (!(l & (1L << 30)) || (w >= VK_LEFT && w <= VK_DOWN))
                    keyboard(UINT(w));
                return 0;
            case WM_MOUSELEAVE:
                canvas->hover = None;
                repaint();
                return 0;
            case WM_RBUTTONDOWN:
                cancel();
                return 0;
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_MOUSEMOVE:
                if (!canvas->working)
                    mouse(msg, w, l);
                return 0;
            case WM_CAPTURECHANGED:
                if (ed_view(canvas->doc).busy) {
                    ed_escape(canvas->doc);
                    repaint();
                }
                return 0;
            }
        }
        return DefWindowProcW(win, msg, w, l);
    }
};

// Drive the real message handler on an invisible window with a synthetic source.
// The regular smoke test never opens the system clipboard.
bool exercise(HWND win, bool isolated) {
    auto &app = *reinterpret_cast<App *>(GetWindowLongPtrW(win, GWLP_USERDATA));
    if (!app.testing)
        return false;
    auto image = sample(960, 600);
    if (!image)
        return false;
    app.canvas = std::make_unique<Canvas>(std::move(image), 1.);
    if (!app.canvas->frame.ok())
        return false;
    auto doc = app.canvas->doc;
    auto drag = [&](int x, int y, int u, int v) {
        SendMessageW(win, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(win, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM((x + u) / 2, (y + v) / 2));
        SendMessageW(win, WM_LBUTTONUP, 0, MAKELPARAM(u, v));
    };
    drag(860, 520, 100, 80);
    if (ed_view(doc).pixel_crop.w != 760 || ed_view(doc).tool != Arrow)
        return false;
    drag(445, 145, 583, 187);
    if (!ed_view(doc).undo)
        return false;
    SendMessageW(win, WM_KEYDOWN, 'T', 0);
    SendMessageW(win, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(150, 385));
    if (!app.input)
        return false;
    SetWindowTextW(app.input, L"金曜日");
    SendMessageW(win, endTyping, TRUE, reinterpret_cast<LPARAM>(app.input));
    if (app.input)
        return false;
    SendMessageW(win, WM_KEYDOWN, VK_RETURN, 0);
    if (!app.canvas->working)
        return false;
    SendMessageW(win, WM_KEYDOWN, VK_ESCAPE, 0);
    app.ready();
    if (!app.canvas || app.canvas->working)
        return false;
    if (isolated) {
        SendMessageW(win, WM_KEYDOWN, VK_RETURN, 0);
        app.ready();
        if (app.canvas)
            return false;
        auto got = fromClipboard(win);
        if (!got || got->w != 760 || got->h != 440)
            return false;
        // Exercise the normal capture path on the disposable hosted desktop only.
        // The desktop is discarded with Escape, never copied, saved or uploaded.
        if (!app.shortcut(0))
            return false;
        SendMessageW(win, WM_HOTKEY, keyBase, MAKELPARAM(keys[0].mods, keys[0].vk));
        bool displayed = IsWindowVisible(win) && app.canvas &&
                         app.canvas->source->w == app.screen.right - app.screen.left &&
                         app.canvas->source->h == app.screen.bottom - app.screen.top;
        SendMessageW(win, WM_KEYDOWN, VK_ESCAPE, 0);
        app.shortcut(3);
        if (!displayed || IsWindowVisible(win) || app.canvas)
            return false;
    } else
        app.close(false);
    return true;
}
static LRESULT CALLBACK wndProc(HWND win, UINT msg, WPARAM w, LPARAM l) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(win, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        app->win = win;
        SetWindowLongPtrW(win, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    return app ? app->message(msg, w, l) : DefWindowProcW(win, msg, w, l);
}
static int run(bool testing, bool isolated) {
    App app;
    app.testing = testing;
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof cls;
    cls.lpfnWndProc = wndProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hIcon = LoadIconW(cls.hInstance, MAKEINTRESOURCEW(1));
    cls.lpszClassName = L"Satto.Screenshot";
    if (!RegisterClassExW(&cls))
        return 1;
    HWND window =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, cls.lpszClassName, L"Satto",
                        WS_POPUP | WS_CLIPCHILDREN, 0, 0, 960, 600, nullptr, nullptr, cls.hInstance, &app);
    if (!window)
        return 1;
    // Disable rounded corners for an edge-to-edge screenshot.
    DWORD corners = 1;
    DwmSetWindowAttribute(window, 33, &corners, sizeof corners);
    if (testing) {
        int rc = smoke(window, isolated);
        DestroyWindow(window);
        return rc;
    }
    app.init();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}
} // namespace satto

extern "C" int satto_run() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool testing = argv && argc >= 2 && wcscmp(argv[1], L"--smoke-test") == 0;
    wchar_t runner[32]{};
    GetEnvironmentVariableW(L"RUNNER_ENVIRONMENT", runner, DWORD(std::size(runner)));
    bool isolated = testing && argc == 3 && wcscmp(argv[2], L"--ci-desktop") == 0 &&
                    GetEnvironmentVariableW(L"GITHUB_ACTIONS", nullptr, 0) > 0 &&
                    wcscmp(runner, L"github-hosted") == 0;
    LocalFree(argv);
    if (testing && argc > 2 && !isolated)
        return 2;
    HANDLE lock = nullptr;
    if (!testing) {
        lock = CreateMutexW(nullptr, FALSE, L"Local\\Satto.ScreenEditor");
        if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (lock)
                CloseHandle(lock);
            return 0;
        }
    }
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token = 0;
    int code = 1;
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) == Gdiplus::Ok) {
        code = satto::run(testing, isolated);
        Gdiplus::GdiplusShutdown(token);
    }
    OleUninitialize();
    if (lock)
        CloseHandle(lock);
    return code;
}
