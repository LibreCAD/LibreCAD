// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the actual exports without registering a shell extension.
#include <windows.h>
#include <objbase.h>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        return 1;
    }
    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) {
        return 2;
    }
    const auto getFactory = reinterpret_cast<decltype(&DllGetClassObject)>(
        GetProcAddress(dll, "DllGetClassObject"));
    const auto canUnload = reinterpret_cast<decltype(&DllCanUnloadNow)>(
        GetProcAddress(dll, "DllCanUnloadNow"));
    if (!getFactory || !canUnload || canUnload() != S_OK) {
        return 3;
    }
    CLSID clsid{};
    if (FAILED(CLSIDFromString(L"{B5251AB4-7108-413B-ADD9-F31DA8D9E07C}", &clsid))) {
        return 4;
    }
    IClassFactory* factory = nullptr;
    if (FAILED(getFactory(clsid, IID_PPV_ARGS(&factory))) || canUnload() != S_FALSE) {
        return 5;
    }
    IUnknown* object = nullptr;
    const HRESULT hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&object));
    factory->Release();
    if (FAILED(hr) || canUnload() != S_FALSE) {
        return 6;
    }
    object->Release();
    if (canUnload() != S_OK) {
        return 7;
    }
    FreeLibrary(dll);
    return 0;
}
