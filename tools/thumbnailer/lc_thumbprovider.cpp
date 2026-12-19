/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License as published by the Free Software
** Foundation either version 2 of the License, or (at your option)
**  any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
* USA
**
**********************************************************************/

// Windows Explorer thumbnail handler for .dxf and .dwg files.
//
// An in-process COM server implementing IInitializeWithStream and
// IThumbnailProvider. Explorer hosts it in an isolated surrogate process and
// hands it the file as a stream; it parses the drawing with libdxfrw and
// draws it with GDI+. It does not load Qt or any other part of LibreCAD.

#include <windows.h>
#include <new>
#include <shlobj.h>
#include <shlwapi.h>
#include <thumbcache.h>

#include <atomic>
#include <string>
#include <vector>

#include "lc_thumbrender.h"
#include "lc_thumbscene.h"

namespace {

// {B5251AB4-7108-413B-ADD9-F31DA8D9E07C}
const CLSID CLSID_LCThumbnailProvider = {
    0xb5251ab4, 0x7108, 0x413b, {0xad, 0xd9, 0xf3, 0x1d, 0xa8, 0xd9, 0xe0, 0x7c}};
const wchar_t kClsidString[] = L"{B5251AB4-7108-413B-ADD9-F31DA8D9E07C}";
const wchar_t kProviderName[] = L"LibreCAD DXF/DWG Thumbnail Provider";
/** Windows' IThumbnailProvider handler category. */
const wchar_t kThumbnailHandlerKey[] = L"ShellEx\\{E357FCCD-A995-4576-B01F-234630154E96}";
const wchar_t* const kExtensions[] = {L".dxf", L".dwg"};

/** Bigger drawings get the plain icon: parsing them would hold up Explorer. */
constexpr ULONGLONG kMaxFileBytes = 64ull * 1024 * 1024;

HMODULE g_module = nullptr;
std::atomic<long> g_objects{0};
std::atomic<long> g_locks{0};

// ---------------------------------------------------------------------------

class ThumbnailProvider final : public IInitializeWithStream, public IThumbnailProvider {
public:
    ThumbnailProvider() { ++g_objects; }

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        static const QITAB qit[] = {
            QITABENT(ThumbnailProvider, IInitializeWithStream),
            QITABENT(ThumbnailProvider, IThumbnailProvider),
            {nullptr, 0},
        };
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++m_refs; }
    IFACEMETHODIMP_(ULONG) Release() override {
        const long refs = --m_refs;
        if (refs == 0) {
            delete this;
        }
        return static_cast<ULONG>(refs);
    }

    // IInitializeWithStream
    IFACEMETHODIMP Initialize(IStream* stream, DWORD) override {
        if (stream == nullptr) {
            return E_INVALIDARG;
        }
        if (m_stream != nullptr) {
            return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        }
        m_stream = stream;
        m_stream->AddRef();
        return S_OK;
    }

    // IThumbnailProvider
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha) override {
        if (phbmp == nullptr || pdwAlpha == nullptr) {
            return E_POINTER;
        }
        *phbmp = nullptr;
        *pdwAlpha = WTSAT_RGB;
        if (m_stream == nullptr) {
            return E_UNEXPECTED;
        }
        try {
            std::vector<std::uint8_t> bytes;
            HRESULT hr = readStream(bytes);
            if (FAILED(hr)) {
                return hr;
            }
            wchar_t tempPath[MAX_PATH + 1] = {};
            const DWORD tempLen = GetTempPathW(MAX_PATH + 1, tempPath);
            std::string tempDir;
            if (tempLen > 0 && tempLen <= MAX_PATH) {
                const int n = WideCharToMultiByte(CP_UTF8, 0, tempPath, static_cast<int>(tempLen),
                                                  nullptr, 0, nullptr, nullptr);
                tempDir.resize(static_cast<std::size_t>(n));
                WideCharToMultiByte(CP_UTF8, 0, tempPath, static_cast<int>(tempLen), tempDir.data(),
                                    n, nullptr, nullptr);
            }

            lc_thumb::Scene scene;
            if (!lc_thumb::loadScene(bytes.data(), bytes.size(), scene, {}, tempDir)
                || scene.empty()) {
                return E_FAIL;   // Explorer falls back to the file type icon
            }
            bytes.clear();
            bytes.shrink_to_fit();

            lc_thumb::GdiplusSession gdiplus;
            if (!gdiplus.ok()) {
                return E_FAIL;
            }
            std::unique_ptr<Gdiplus::Bitmap> bitmap = lc_thumb::render(scene, cx);
            if (!bitmap) {
                return E_FAIL;
            }
            HBITMAP hbmp = nullptr;
            if (bitmap->GetHBITMAP(Gdiplus::Color(255, 0, 0, 0), &hbmp) != Gdiplus::Ok) {
                return E_FAIL;
            }
            *phbmp = hbmp;
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }

private:
    ~ThumbnailProvider() {
        if (m_stream != nullptr) {
            m_stream->Release();
        }
        --g_objects;
    }

    HRESULT readStream(std::vector<std::uint8_t>& out) {
        STATSTG stat = {};
        if (SUCCEEDED(m_stream->Stat(&stat, STATFLAG_NONAME))) {
            if (stat.cbSize.QuadPart > kMaxFileBytes) {
                return E_FAIL;
            }
            out.reserve(static_cast<std::size_t>(stat.cbSize.QuadPart));
        }
        LARGE_INTEGER zero = {};
        m_stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        std::uint8_t chunk[64 * 1024];
        for (;;) {
            ULONG read = 0;
            const HRESULT hr = m_stream->Read(chunk, sizeof(chunk), &read);
            if (FAILED(hr)) {
                return hr;
            }
            out.insert(out.end(), chunk, chunk + read);
            if (out.size() > kMaxFileBytes) {
                return E_FAIL;
            }
            if (hr == S_FALSE || read == 0) {
                break;
            }
        }
        return out.empty() ? E_FAIL : S_OK;
    }

    std::atomic<long> m_refs{1};
    IStream* m_stream = nullptr;
};

// ---------------------------------------------------------------------------

class ClassFactory final : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        static const QITAB qit[] = {
            QITABENT(ClassFactory, IClassFactory),
            {nullptr, 0},
        };
        return QISearch(this, qit, riid, ppv);
    }
    // The factory is a static object; COM never frees it.
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }

    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (ppv == nullptr) {
            return E_POINTER;
        }
        *ppv = nullptr;
        if (outer != nullptr) {
            return CLASS_E_NOAGGREGATION;
        }
        auto* provider = new (std::nothrow) ThumbnailProvider();
        if (provider == nullptr) {
            return E_OUTOFMEMORY;
        }
        const HRESULT hr = provider->QueryInterface(riid, ppv);
        provider->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        if (lock) {
            ++g_locks;
        } else {
            --g_locks;
        }
        return S_OK;
    }
};

ClassFactory g_factory;

// ---------------------------------------------------------------------------
// Registration

bool isElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elevation = {};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

/**
 * HKLM\Software\Classes when elevated (the installer), otherwise
 * HKCU\Software\Classes, so a plain `regsvr32` works for one user.
 */
HKEY openClassesRoot() {
    HKEY root = nullptr;
    const HKEY hive = isElevated() ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    if (RegCreateKeyExW(hive, L"Software\\Classes", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &root,
                        nullptr) != ERROR_SUCCESS) {
        return nullptr;
    }
    return root;
}

HRESULT setString(HKEY root, const std::wstring& subkey, const wchar_t* name,
                  const std::wstring& value) {
    const LSTATUS st = RegSetKeyValueW(root, subkey.c_str(), name, REG_SZ, value.c_str(),
                                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    return HRESULT_FROM_WIN32(st);
}

std::wstring modulePath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(g_module, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) {
            return {};
        }
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (ppv == nullptr) {
        return E_POINTER;
    }
    *ppv = nullptr;
    if (!IsEqualCLSID(clsid, CLSID_LCThumbnailProvider)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() {
    return (g_objects == 0 && g_locks == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    const std::wstring path = modulePath();
    if (path.empty()) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    HKEY root = openClassesRoot();
    if (root == nullptr) {
        return E_ACCESSDENIED;
    }
    const std::wstring clsidKey = std::wstring(L"CLSID\\") + kClsidString;
    HRESULT hr = setString(root, clsidKey, nullptr, kProviderName);
    if (SUCCEEDED(hr)) {
        hr = setString(root, clsidKey + L"\\InprocServer32", nullptr, path);
    }
    if (SUCCEEDED(hr)) {
        hr = setString(root, clsidKey + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    }
    for (const wchar_t* ext : kExtensions) {
        if (SUCCEEDED(hr)) {
            hr = setString(root, std::wstring(ext) + L"\\" + kThumbnailHandlerKey, nullptr,
                           kClsidString);
        }
    }
    RegCloseKey(root);
    if (SUCCEEDED(hr)) {
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }
    return hr;
}

STDAPI DllUnregisterServer() {
    HKEY root = openClassesRoot();
    if (root == nullptr) {
        return E_ACCESSDENIED;
    }
    for (const wchar_t* ext : kExtensions) {
        // Only remove the handler entry if it is still ours.
        const std::wstring handlerKey = std::wstring(ext) + L"\\" + kThumbnailHandlerKey;
        wchar_t value[64] = {};
        DWORD size = sizeof(value);
        if (RegGetValueW(root, handlerKey.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value, &size)
                == ERROR_SUCCESS
            && _wcsicmp(value, kClsidString) == 0) {
            RegDeleteTreeW(root, handlerKey.c_str());
        }
    }
    RegDeleteTreeW(root, (std::wstring(L"CLSID\\") + kClsidString).c_str());
    RegCloseKey(root);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}
