#include "remix_api.h"

#include "log.h"
#include "../engine/renderer.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <initializer_list>

namespace gta2dx9 {
namespace {

bool               g_available = false;
bool               g_atmosphere = false;
remixapi_Interface g_interface = {};
char               g_status[160] = "not initialised";
int                g_attempts = 0;

// The bridge server is a separate process that finishes starting only after the
// game has pumped messages for a moment, so an early failure is not final. It
// is not worth retrying forever either - a stock d3d9.dll will never grow the
// export.
const int kMaxAttempts = 600;

void SetStatus(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(g_status, sizeof(g_status) - 1, format, args);
    va_end(args);
    g_status[sizeof(g_status) - 1] = '\0';
}

}  // namespace

bool RemixApiInit(IDirect3DDevice9* device) {
    if (g_available) return true;
    if (g_attempts >= kMaxAttempts) return false;
    ++g_attempts;

    // GTA 2 Recompiled: a 64-bit process, so the API is the runtime's own: no
    // bridge in between, and the table is filled by field name from the same
    // header version this is built against (Remix Plus 1.5+, API 0.1000). The
    // module is the one the device's Direct3D came from, not whatever answers to
    // "d3d9.dll": the system library goes by that name too.
    HMODULE module = gta2::D3D9Module();
    const char* moduleName = "the Remix runtime";
    if (!module) {
        SetStatus("no Direct3D 9 module loaded yet");
        return false;
    }

    using InitFn = remixapi_ErrorCode(REMIXAPI_PTR*)(const remixapi_InitializeLibraryInfo*,
                                                     remixapi_Interface*);
    const auto initialize =
        reinterpret_cast<InitFn>(GetProcAddress(module, "remixapi_InitializeLibrary"));
    if (!initialize) {
        // The system d3d9.dll: no Remix. Stop asking.
        g_attempts = kMaxAttempts;
        SetStatus("Direct3D 9 without Remix (no remixapi_InitializeLibrary): rasterised, no lights");
        Log("remix: %s", g_status);
        return false;
    }

    const remixapi_InitializeLibraryInfo info = {
        REMIXAPI_STRUCT_TYPE_INITIALIZE_LIBRARY_INFO, nullptr,
        REMIXAPI_VERSION_MAKE(REMIXAPI_VERSION_MAJOR, REMIXAPI_VERSION_MINOR,
                              REMIXAPI_VERSION_PATCH)};
    // Room past the end of our own table, in case the runtime's is longer.
    struct {
        remixapi_Interface table;
        void* spare[64];
    } candidate = {};
    const remixapi_ErrorCode rc = initialize(&info, &candidate.table);
    if (rc == REMIXAPI_ERROR_CODE_INCOMPATIBLE_VERSION) {
        // NVIDIA's own runtime speaks an older API (0.6.x) than this header.
        g_attempts = kMaxAttempts;
        SetStatus("%s speaks another Remix API version (code %d): lights off, use Remix Plus "
                  "1.5 or newer", moduleName, static_cast<int>(rc));
        Log("remix: %s", g_status);
        return false;
    }
    if (rc != REMIXAPI_ERROR_CODE_SUCCESS) {
        SetStatus("%s: remixapi_InitializeLibrary failed (code %d)", moduleName,
                  static_cast<int>(rc));
        if (g_attempts == 1) Log("remix: %s", g_status);
        return false;
    }
    const remixapi_Interface& t = candidate.table;
    if (!t.CreateLight || !t.DestroyLight || !t.DrawLightInstance) {
        g_attempts = kMaxAttempts;
        SetStatus("%s: the Remix API table has no light functions; lights off", moduleName);
        Log("remix: %s", g_status);
        return false;
    }

    // In-process, the API has to be told which device it serves: every
    // CreateLight answers REMIX_DEVICE_WAS_NOT_REGISTERED (7) until it is. The
    // bridge did this for the 32-bit original. The device has to be the Ex one.
    if (!device) {
        SetStatus("%s: no device to register yet", moduleName);
        return false;
    }
    if (t.dxvk_RegisterD3D9Device) {
        // A device made through plain Direct3DCreate9 refuses the Ex interface to
        // QueryInterface, and an Ex device would refuse the D3DPOOL_MANAGED
        // resources this renderer is built on. But dxvk's device object is one
        // class whatever it was asked for (it derives from IDirect3DDevice9Ex),
        // and the runtime tells its own devices apart with a dynamic_cast to that
        // class, not with QueryInterface. So the device itself is what is handed
        // over; a device that is not the runtime's is refused with code 6.
        IDirect3DDevice9Ex* deviceEx = nullptr;
        const bool queried = SUCCEEDED(device->QueryInterface(
            __uuidof(IDirect3DDevice9Ex), reinterpret_cast<void**>(&deviceEx))) && deviceEx;
        if (!queried) deviceEx = static_cast<IDirect3DDevice9Ex*>(device);
        const remixapi_ErrorCode reg = t.dxvk_RegisterD3D9Device(deviceEx);
        if (queried) deviceEx->Release();
        if (reg != REMIXAPI_ERROR_CODE_SUCCESS && reg != REMIXAPI_ERROR_CODE_ALREADY_EXISTS) {
            g_attempts = kMaxAttempts;
            SetStatus("%s: dxvk_RegisterD3D9Device failed (code %d); lights off", moduleName,
                      static_cast<int>(reg));
            Log("remix: %s", g_status);
            return false;
        }
        Log("remix: device %p registered with the API (code %d)", static_cast<void*>(device),
            static_cast<int>(reg));
    } else {
        Log("remix: the API table has no dxvk_RegisterD3D9Device; lights may be refused");
    }

    g_interface = t;
    g_available = true;
    g_atmosphere = t.SetConfigVariable != nullptr;
    SetStatus("ready (x64 runtime, API %d.%d)", REMIXAPI_VERSION_MAJOR, REMIXAPI_VERSION_MINOR);
    Log("remix: %s", g_status);

    // Turn the sky on, so rtx.conf does not have to name a sky mode that only
    // some runtimes have. rtx.skyMode 1 is the atmosphere in Remix Plus (Numos
    // from 1.5), and it is what the day/night clock moves the sun across.
    if (g_atmosphere) {
        const bool sky = RemixSetConfig("rtx.skyMode", "1");
        Log("remix: rtx.skyMode = 1 (atmospheric sky) %s", sky ? "set" : "refused");
        if (!sky) g_atmosphere = false;
    }
    return true;
}

void RemixApiShutdown() {
    if (g_available && g_interface.Shutdown) g_interface.Shutdown();
    g_available = false;
    g_interface = remixapi_Interface{};
    SetStatus("shut down");
}

bool RemixApiAvailable() { return g_available; }

bool RemixApiHasAtmosphere() { return g_available && g_atmosphere; }

const remixapi_Interface* RemixApi() { return g_available ? &g_interface : nullptr; }

const char* RemixApiStatusText() { return g_status; }

bool RemixSetConfig(const char* key, const char* value) {
    if (!g_available || !g_interface.SetConfigVariable || !key || !value) return false;
    return g_interface.SetConfigVariable(key, value) == REMIXAPI_ERROR_CODE_SUCCESS;
}

}  // namespace gta2dx9
