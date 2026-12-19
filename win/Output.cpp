#include "Satto.h"
#include <commdlg.h>
#include <ole2.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <cstring>

namespace satto {
static UINT pngFormat() {
    static auto id = RegisterClipboardFormatW(L"PNG");
    return id;
}
struct Clipboard {
    bool open = false;
    explicit Clipboard(HWND owner) {
        // Other applications can temporarily own the lock after a copy.
        for (int n = 0; n < 6; ++n) {
            if (OpenClipboard(owner)) {
                open = true;
                break;
            }
            Sleep(5);
        }
    }
    ~Clipboard() {
        if (open)
            CloseClipboard();
    }
};
static HGLOBAL bytes(const void *data, size_t count, const void *extra = nullptr, size_t rest = 0) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, count + rest);
    if (!h)
        return nullptr;
    auto p = static_cast<uint8_t *>(GlobalLock(h));
    if (!p) {
        GlobalFree(h);
        return nullptr;
    }
    std::memcpy(p, data, count);
    if (rest)
        std::memcpy(p + count, extra, rest);
    GlobalUnlock(h);
    return h;
}
static HGLOBAL dib(const Picture &pic) {
    BITMAPV5HEADER v{};
    v.bV5Size = sizeof v;
    v.bV5Width = pic.w;
    v.bV5Height = -pic.h;
    v.bV5Planes = 1;
    v.bV5BitCount = 32;
    v.bV5Compression = BI_BITFIELDS;
    v.bV5SizeImage = DWORD(pic.bgra.size());
    v.bV5RedMask = 0xff0000;
    v.bV5GreenMask = 0xff00;
    v.bV5BlueMask = 0xff;
    v.bV5AlphaMask = 0xff000000;
    v.bV5CSType = 0x73524742; // LCS_sRGB, without a multicharacter literal
    v.bV5Intent = LCS_GM_IMAGES;
    return bytes(&v, sizeof v, pic.bgra.data(), pic.bgra.size());
}
bool toClipboard(HWND owner, const Picture &pic) {
    struct Block {
        HGLOBAL value;
        ~Block() {
            if (value)
                GlobalFree(value);
        }
        bool give(UINT fmt) {
            if (!SetClipboardData(fmt, value))
                return false;
            value = nullptr;
            return true;
        }
    };
    DWORD local = 0;
    const UINT sync = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    Block policy{bytes(&local, sizeof local)}, png{bytes(pic.png.data(), pic.png.size())}, pixels{dib(pic)};
    if (!sync || !pngFormat() || !policy.value || !png.value || !pixels.value)
        return false;
    Clipboard board(owner);
    if (!board.open || !EmptyClipboard() || !policy.give(sync))
        return false;
    bool ok = png.give(pngFormat());
    return pixels.give(CF_DIBV5) || ok;
}
Image fromClipboard(HWND owner) {
    Clipboard board(owner);
    if (!board.open)
        return {};
    // Prefer the PNG when possible. Flatten transparent pixels onto white.
    if (auto data = GetClipboardData(pngFormat())) {
        auto size = GlobalSize(data);
        if (size > 0 && size <= 256 * 1024 * 1024) {
            auto raw = static_cast<const BYTE *>(GlobalLock(data));
            IStream *stream = raw ? SHCreateMemStream(raw, UINT(size)) : nullptr;
            if (raw)
                GlobalUnlock(data);
            if (stream) {
                Image out;
                {
                    gp::Bitmap png(stream, FALSE);
                    int w = int(png.GetWidth()), h = int(png.GetHeight());
                    if (validSize(w, h)) {
                        out = std::make_unique<Surface>(w, h);
                        if (out->ok()) {
                            gp::Graphics g(out->dc);
                            g.Clear(ink(5));
                            if (g.DrawImage(&png, 0, 0, w, h) != gp::Ok)
                                out.reset();
                        } else
                            out.reset();
                    }
                }
                stream->Release();
                if (out)
                    return out;
            }
        }
    }
    auto h = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
    BITMAP meta{};
    if (!h || !GetObjectW(h, sizeof meta, &meta) || !validSize(meta.bmWidth, meta.bmHeight))
        return {};
    auto out = std::make_unique<Surface>(meta.bmWidth, meta.bmHeight);
    if (!out->ok())
        return {};
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = out->w;
    info.bmiHeader.biHeight = -out->h;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biPlanes = 1;
    if (GetDIBits(out->dc, h, 0, out->h, out->pixels, &info, DIB_RGB_COLORS) != out->h)
        return {};
    return out;
}
static std::wstring filename() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"Satto%04u%02u%02u%02u%02u%02u%03u.png", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond, t.wMilliseconds);
    return name;
}
bool savePNG(HWND window, const Picture &pic) {
    wchar_t path[32768]{};
    auto name = filename();
    name.copy(path, name.size());
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = window;
    dialog.lpstrFilter = L"PNG (*.png)\0*.png\0";
    dialog.lpstrDefExt = L"png";
    dialog.lpstrFile = path;
    dialog.nMaxFile = DWORD(std::size(path));
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetSaveFileNameW(&dialog))
        return false;
    // Commit only a complete PNG. A failed write must leave an existing file intact.
    std::wstring stage = std::wstring(path) + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file =
        CreateFileW(stage.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = false;
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        ok = WriteFile(file, pic.png.data(), DWORD(pic.png.size()), &written, nullptr) &&
             written == pic.png.size() && FlushFileBuffers(file);
        CloseHandle(file);
        ok = ok && MoveFileExW(stage.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok)
            DeleteFileW(stage.c_str());
    }
    if (!ok)
        MessageBoxW(window, L"保存できませんでした。保存先を確認してください。", L"Satto", MB_ICONWARNING);
    return ok;
}

// The receiver may ask for image bytes or a virtual PNG file. Never expose the
// original desktop bitmap, document, clipboard contents or a temporary file.
class Transfer final : public IDataObject, public IDropSource {
    LONG refs = 1;
    std::unique_ptr<Picture> pic;
    std::wstring name = filename();
    FORMATETC formats[4] = {{CLIPFORMAT(pngFormat()), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                            {CF_DIBV5, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                            {CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW)), nullptr,
                             DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                            {CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILECONTENTS)), nullptr,
                             DVASPECT_CONTENT, 0, TYMED_ISTREAM | TYMED_HGLOBAL}};

  public:
    explicit Transfer(std::unique_ptr<Picture> p) : pic(std::move(p)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **object) override {
        if (!object)
            return E_POINTER;
        if (id == IID_IUnknown || id == IID_IDataObject)
            *object = static_cast<IDataObject *>(this);
        else if (id == IID_IDropSource)
            *object = static_cast<IDropSource *>(this);
        else {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = InterlockedDecrement(&refs);
        if (!n)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL esc, DWORD state) override {
        if (esc || (state & MK_RBUTTON))
            return DRAGDROP_S_CANCEL;
        return (state & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *f) override {
        if (!f)
            return E_POINTER;
        for (const auto &option : formats) {
            if (f->cfFormat != option.cfFormat)
                continue;
            if (f->dwAspect != DVASPECT_CONTENT)
                return DV_E_DVASPECT;
            if (f->lindex != option.lindex)
                return DV_E_LINDEX;
            return (f->tymed & option.tymed) ? S_OK : DV_E_TYMED;
        }
        return DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *f, STGMEDIUM *out) override {
        if (!out)
            return E_POINTER;
        *out = {};
        HRESULT result = QueryGetData(f);
        if (FAILED(result))
            return result;
        if (f->cfFormat == formats[3].cfFormat && (f->tymed & TYMED_ISTREAM)) {
            out->tymed = TYMED_ISTREAM;
            out->pstm = SHCreateMemStream(pic->png.data(), UINT(pic->png.size()));
            return out->pstm ? S_OK : E_OUTOFMEMORY;
        }
        out->tymed = TYMED_HGLOBAL;
        if (f->cfFormat == CF_DIBV5)
            out->hGlobal = dib(*pic);
        else if (f->cfFormat == formats[2].cfFormat) {
            FILEGROUPDESCRIPTORW group{};
            group.cItems = 1;
            FILEDESCRIPTORW &desc = group.fgd[0];
            desc.dwFlags = FD_FILESIZE | FD_ATTRIBUTES | FD_UNICODE;
            desc.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
            desc.nFileSizeLow = DWORD(pic->png.size());
            name.copy(desc.cFileName, name.size());
            out->hGlobal = bytes(&group, sizeof group);
        } else
            out->hGlobal = bytes(pic->png.data(), pic->png.size());
        return out->hGlobal ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD mode, IEnumFORMATETC **out) override {
        return mode == DATADIR_GET ? SHCreateStdEnumFmtEtc(4, formats, out) : E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) override {
        if (out)
            out->ptd = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }
};
bool dragPNG(HWND owner, std::unique_ptr<Picture> picture) {
    auto transfer = new Transfer(std::move(picture));
    ShowWindow(owner, SW_HIDE);
    DWORD effect = DROPEFFECT_NONE;
    auto status = DoDragDrop(transfer, transfer, DROPEFFECT_COPY, &effect);
    transfer->Release();
    if (status == DRAGDROP_S_DROP && effect == DROPEFFECT_COPY)
        return true;
    ShowWindow(owner, SW_SHOW);
    SetForegroundWindow(owner);
    return false;
}
bool checkDrag(std::unique_ptr<Picture> picture) {
    auto expected = picture->png;
    auto transfer = new Transfer(std::move(picture));
    IEnumFORMATETC *formats = nullptr;
    bool ok = SUCCEEDED(transfer->EnumFormatEtc(DATADIR_GET, &formats));
    FORMATETC f{};
    int count = 0;
    while (ok && formats->Next(1, &f, nullptr) == S_OK) {
        STGMEDIUM data{};
        if (FAILED(transfer->GetData(&f, &data))) {
            ok = false;
            break;
        }
        ++count;
        if (data.tymed == TYMED_ISTREAM) {
            std::vector<uint8_t> file(expected.size());
            ULONG read = 0;
            ok = data.pstm->Read(file.data(), ULONG(file.size()), &read) == S_OK && file == expected;
        } else
            ok = data.hGlobal != nullptr;
        ReleaseStgMedium(&data);
    }
    if (formats)
        formats->Release();
    transfer->Release();
    return ok && count == 4;
}
} // namespace satto
