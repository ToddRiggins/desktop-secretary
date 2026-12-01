#include "ui/drag_source.h"

#include <objidl.h>
#include <ole2.h>
#include <oleidl.h>
#include <shlobj.h>
#include <shellapi.h>

#include <cstring>
#include <utility>

namespace {

FORMATETC FileFormat() {
    FORMATETC format{};
    format.cfFormat = CF_HDROP;
    format.ptd = nullptr;
    format.dwAspect = DVASPECT_CONTENT;
    format.lindex = -1;
    format.tymed = TYMED_HGLOBAL;
    return format;
}

class FileFormatEnumerator final : public IEnumFORMATETC {
public:
    FileFormatEnumerator() = default;

    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) {
            *object = static_cast<IEnumFORMATETC*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refs_));
    }

    STDMETHODIMP_(ULONG) Release() override {
        const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&refs_));
        if (refs == 0) delete this;
        return refs;
    }

    STDMETHODIMP Next(ULONG count, FORMATETC* formats, ULONG* fetched) override {
        if (!formats) return E_POINTER;
        ULONG copied = 0;
        while (copied < count && index_ == 0) {
            formats[copied] = FileFormat();
            ++copied;
            index_ = 1;
        }
        if (fetched) *fetched = copied;
        return copied == count ? S_OK : S_FALSE;
    }

    STDMETHODIMP Skip(ULONG count) override {
        if (count == 0) return S_OK;
        if (index_ != 0) return S_FALSE;
        index_ = 1;
        return count == 1 ? S_OK : S_FALSE;
    }

    STDMETHODIMP Reset() override {
        index_ = 0;
        return S_OK;
    }

    STDMETHODIMP Clone(IEnumFORMATETC** clone) override {
        if (!clone) return E_POINTER;
        auto* copy = new FileFormatEnumerator();
        copy->index_ = index_;
        *clone = copy;
        return S_OK;
    }

private:
    LONG refs_ = 1;
    ULONG index_ = 0;
};

class FileDataObject final : public IDataObject {
public:
    explicit FileDataObject(std::vector<std::wstring> paths) : paths_(std::move(paths)) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *object = static_cast<IDataObject*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refs_));
    }

    STDMETHODIMP_(ULONG) Release() override {
        const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&refs_));
        if (refs == 0) delete this;
        return refs;
    }

    STDMETHODIMP GetData(FORMATETC* format, STGMEDIUM* medium) override {
        if (!format || !medium) return E_POINTER;
        if (format->cfFormat != CF_HDROP || (format->tymed & TYMED_HGLOBAL) == 0) {
            return DV_E_FORMATETC;
        }

        size_t bytes = sizeof(DROPFILES) + sizeof(wchar_t);
        for (const std::wstring& path : paths_) {
            bytes += (path.size() + 1) * sizeof(wchar_t);
        }

        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
        if (!memory) return E_OUTOFMEMORY;

        auto* drop = static_cast<DROPFILES*>(GlobalLock(memory));
        if (!drop) {
            GlobalFree(memory);
            return E_OUTOFMEMORY;
        }
        drop->pFiles = sizeof(DROPFILES);
        drop->fWide = TRUE;

        auto* cursor = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(drop) +
                                                  sizeof(DROPFILES));
        for (const std::wstring& path : paths_) {
            memcpy(cursor, path.c_str(), (path.size() + 1) * sizeof(wchar_t));
            cursor += path.size() + 1;
        }
        *cursor = L'\0';
        GlobalUnlock(memory);

        medium->tymed = TYMED_HGLOBAL;
        medium->hGlobal = memory;
        medium->pUnkForRelease = nullptr;
        return S_OK;
    }

    STDMETHODIMP GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }

    STDMETHODIMP QueryGetData(FORMATETC* format) override {
        if (!format) return E_POINTER;
        return format->cfFormat == CF_HDROP && (format->tymed & TYMED_HGLOBAL)
                   ? S_OK
                   : DV_E_FORMATETC;
    }

    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC*, FORMATETC* output) override {
        if (output) output->ptd = nullptr;
        return E_NOTIMPL;
    }

    STDMETHODIMP SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }

    STDMETHODIMP EnumFormatEtc(DWORD direction, IEnumFORMATETC** enumerator) override {
        if (direction != DATADIR_GET) return E_NOTIMPL;
        if (!enumerator) return E_POINTER;
        *enumerator = new FileFormatEnumerator();
        return S_OK;
    }

    STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }

    STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    LONG refs_ = 1;
    std::vector<std::wstring> paths_;
};

class FileDropSource final : public IDropSource {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropSource) {
            *object = static_cast<IDropSource*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refs_));
    }

    STDMETHODIMP_(ULONG) Release() override {
        const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&refs_));
        if (refs == 0) delete this;
        return refs;
    }

    STDMETHODIMP QueryContinueDrag(BOOL escape, DWORD) override {
        if (escape) return DRAGDROP_S_CANCEL;
        if ((GetKeyState(VK_LBUTTON) & 0x8000) == 0) return DRAGDROP_S_DROP;
        return S_OK;
    }

    STDMETHODIMP GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

private:
    LONG refs_ = 1;
};

}  // namespace

DWORD DoFileDragDrop(HWND, std::vector<std::wstring> paths) {
    if (paths.empty()) return DROPEFFECT_NONE;

    auto* data = new FileDataObject(std::move(paths));
    auto* source = new FileDropSource();
    DWORD effect = DROPEFFECT_NONE;
    const HRESULT result = DoDragDrop(data, source,
                                      DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK,
                                      &effect);
    data->Release();
    source->Release();
    return SUCCEEDED(result) ? effect : DROPEFFECT_NONE;
}
