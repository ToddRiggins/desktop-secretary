#pragma once

#include <windows.h>
#include <ole2.h>
#include <oleidl.h>

#include <string>
#include <vector>

struct IDropSink {
    virtual ~IDropSink() = default;
    virtual bool CanMovePaths() const = 0;
    // Returns true when the drop was accepted. Moving may finish asynchronously.
    virtual bool OnPathsDropped(const std::vector<std::wstring>& paths, POINT screen_point) = 0;
};

// Accepts shell file drops and moves them itself. The target reports an
// optimized move, so the shell source must not delete the originals.
class DropTarget final : public IDropTarget {
public:
    explicit DropTarget(IDropSink* sink) : sink_(sink) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP DragEnter(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override;
    STDMETHODIMP DragOver(DWORD keys, POINTL point, DWORD* effect) override;
    STDMETHODIMP DragLeave() override;
    STDMETHODIMP Drop(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override;

private:
    static bool HasFiles(IDataObject* data);

    IDropSink* sink_;
    LONG refs_ = 1;
    bool has_files_ = false;
};
