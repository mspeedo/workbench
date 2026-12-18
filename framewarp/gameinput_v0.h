#pragma once
// Minimal Windows GameInput v0 COM ABI declarations (from Microsoft GameInput include/v0/GameInput.h).
// Loaded dynamically at runtime via LoadLibraryW(L"GameInput.dll") / L"GameInputRedist.dll"
// so there is no build-time GDK/NuGet dependency and clean fallback when unavailable.
#include <unknwn.h>
#include <cstddef>
#include <cstdint>

namespace r2w::gi_v0 {

// {11BE2A7E-4254-445A-9C09-FFC40F006918}
inline constexpr GUID kIID_IGameInput = {
    0x11BE2A7Eu, 0x4254u, 0x445Au, {0x9Cu, 0x09u, 0xFFu, 0xC4u, 0x0Fu, 0x00u, 0x69u, 0x18u}
};

inline constexpr uint32_t kKindMouse = 0x00000020u;

struct MouseState {
    uint32_t buttons;
    int64_t positionX;
    int64_t positionY;
    int64_t wheelX;
    int64_t wheelY;
};

static_assert(offsetof(MouseState, positionX) == 8 && sizeof(MouseState) == 40,
              "GameInput v0 MouseState ABI mismatch");

struct IReading;
using ReadingCallback = void (CALLBACK*)(uint64_t token, void* context, IReading* reading, bool has_overrun);

struct IReading : public IUnknown {
    virtual uint32_t STDMETHODCALLTYPE GetInputKind() = 0;
    virtual uint64_t STDMETHODCALLTYPE GetSequenceNumber(uint32_t input_kind) = 0;
    virtual uint64_t STDMETHODCALLTYPE GetTimestamp() = 0;
    virtual void STDMETHODCALLTYPE GetDevice(IUnknown** device) = 0;
    virtual bool STDMETHODCALLTYPE GetRawReport(IUnknown** report) = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerAxisCount() = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerAxisState(uint32_t count, float* state) = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerButtonCount() = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerButtonState(uint32_t count, bool* state) = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerSwitchCount() = 0;
    virtual uint32_t STDMETHODCALLTYPE GetControllerSwitchState(uint32_t count, void* state) = 0;
    virtual uint32_t STDMETHODCALLTYPE GetKeyCount() = 0;
    virtual uint32_t STDMETHODCALLTYPE GetKeyState(uint32_t count, void* state) = 0;
    virtual bool STDMETHODCALLTYPE GetMouseState(MouseState* state) = 0;
};

struct IGameInput : public IUnknown {
    virtual uint64_t STDMETHODCALLTYPE GetCurrentTimestamp() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentReading(uint32_t input_kind, IUnknown* device, IReading** reading) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetNextReading(IReading* ref, uint32_t input_kind, IUnknown* device, IReading** reading) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPreviousReading(IReading* ref, uint32_t input_kind, IUnknown* device, IReading** reading) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTemporalReading(uint64_t timestamp, IUnknown* device, IReading** reading) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterReadingCallback(
        IUnknown* device, uint32_t input_kind, float analog_threshold,
        void* context, ReadingCallback callback, uint64_t* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterDeviceCallback(
        IUnknown* device, uint32_t input_kind, uint32_t status_filter, uint32_t enum_kind,
        void* context, void* callback, uint64_t* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterGuideButtonCallback(
        IUnknown* device, void* context, void* callback, uint64_t* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterKeyboardLayoutCallback(
        IUnknown* device, void* context, void* callback, uint64_t* token) = 0;
    virtual void STDMETHODCALLTYPE StopCallback(uint64_t token) = 0;
    virtual bool STDMETHODCALLTYPE UnregisterCallback(uint64_t token, uint64_t timeout_us) = 0;
};

using InitializeFn = HRESULT (WINAPI*)(REFIID riid, LPVOID* ppv);
using CreateFn = HRESULT (WINAPI*)(IGameInput** game_input);

}  // namespace r2w::gi_v0
