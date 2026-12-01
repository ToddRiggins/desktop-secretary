#include "ui/drop_target.h"

#include <shellapi.h>
#include <shlobj.h>

namespace {

void SetPerformedDropEffect(IDataObject* data, DWORD effect) {
    static const CLIPFORMAT format_id =
        static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PERFORMEDDROPEFFECT));
    if (!format_id || !data) return;

    FORMATETC format{format_id, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (!medium.hGlobal) return;

    auto* value = static_cast<DWORD*>(GlobalLock(medium.hGlobal));
    if (!value) {
        GlobalFree(medium.hGlobal);
        return;
    }
    *value = effect;
    GlobalUnlock(medium.hGlobal);

    if (FAILED(data->SetData(&format, &medium, TRUE))) ReleaseStgMedium(&medium);
}

}  // namespace

STDMETHODIMP DropTarget::QueryInterface(REFIID riid, void** object) {
    if (!object) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDropTarget) {
        *object = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) DropTarget::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refs_));
}

STDMETHODIMP_(ULONG) DropTarget::Release() {
    const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&refs_));
    if (refs == 0) delete this;
    return refs;
}

bool DropTarget::HasFiles(IDataObject* data) {
    if (!data) return false;
    FORMATETC format = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return data->QueryGetData(&format) == S_OK;
}

STDMETHODIMP DropTarget::DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) {
    if (!effect) return E_POINTER;
    has_files_ = sink_ && sink_->CanMovePaths() && HasFiles(data) &&
                 ((*effect & DROPEFFECT_MOVE) != 0);
    *effect = (has_files_ && (*effect & DROPEFFECT_MOVE)) ? DROPEFFECT_MOVE
                                                          : DROPEFFECT_NONE;
    return S_OK;
}

STDMETHODIMP DropTarget::DragOver(DWORD, POINTL, DWORD* effect) {
    if (!effect) return E_POINTER;
    *effect = (has_files_ && sink_ && sink_->CanMovePaths() && (*effect & DROPEFFECT_MOVE))
                  ? DROPEFFECT_MOVE
                  : DROPEFFECT_NONE;
    return S_OK;
}

STDMETHODIMP DropTarget::DragLeave() {
    has_files_ = false;
    return S_OK;
}

STDMETHODIMP DropTarget::Drop(IDataObject* data, DWORD, POINTL point, DWORD* effect) {
    if (!effect) return E_POINTER;
    *effect = DROPEFFECT_NONE;
    if (!has_files_ || !sink_ || !sink_->CanMovePaths()) {
        has_files_ = false;
        return S_OK;
    }

    FORMATETC format = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (!data || FAILED(data->GetData(&format, &medium))) {
        has_files_ = false;
        return S_OK;
    }

    std::vector<std::wstring> paths;
    if (HDROP drop = static_cast<HDROP>(GlobalLock(medium.hGlobal))) {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring path(length + 1, L'\0');
            DragQueryFileW(drop, i, path.data(), length + 1);
            path.resize(length);
            paths.push_back(std::move(path));
        }
        GlobalUnlock(medium.hGlobal);
    }
    ReleaseStgMedium(&medium);

    if (sink_ && !paths.empty()) {
        const bool moved = sink_->OnPathsDropped(paths, POINT{point.x, point.y});
        if (moved) SetPerformedDropEffect(data, DROPEFFECT_NONE);
    }
    has_files_ = false;
    return S_OK;
}
