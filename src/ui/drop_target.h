#pragma once

#include <windows.h>
#include <ole2.h>
#include <oleidl.h>

#include <string>
#include <vector>

struct IDropSink {
    virtual ~IDropSink() = default;
    virtual bool CanMovePaths() const = 0;
    virtual void OnPathsDropped(const std::vector<std::wstring>& paths) = 0;
};

// Accepts shell drops as references. The returned effect is LINK, so Explorer
// never moves or copies the source.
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
};
