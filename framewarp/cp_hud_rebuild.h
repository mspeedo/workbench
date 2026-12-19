// Cyberpunk 2077's two compute shaders that lay the HUD on the frame, rebuilt at run time with
// one extra output: exact fractional HUD coverage written into the alpha channel of the shown
// surface (the game normally writes 1.0 there).
//
// Adapted from chasmlol/reflex2-framewarp-reshade (MIT License).
// Nothing of the game's shaders is kept here: the shaders are recognized by container size and
// DXBC digest, disassembled, patched, reassembled, and validated/signed using Microsoft's
// dxcompiler.dll (+ dxil.dll) if present beside the add-on or in an installed Windows SDK.
// Without those DLLs, the add-on falls back cleanly to its existing FP16-vs-PQ difference mask.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <unknwn.h>
#include <objidl.h>
#include <oleauto.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <cstring>
#include <string>
#include <vector>

namespace r2w::cp_hud_rebuild {

struct Known {
    unsigned int size;
    unsigned char digest[16];
    char kind;
};

// 'A' runs on screen tiles with HUD; 'B' runs on tiles without HUD.
static const Known KNOWN[2] = {
    {21756, {67, 195, 84, 6, 220, 211, 135, 60, 136, 64, 37, 186, 47, 166, 162, 43}, 'A'},
    {9320, {5, 147, 15, 83, 122, 7, 116, 74, 116, 187, 62, 187, 73, 16, 115, 22}, 'B'},
};

inline int known(const void* code, size_t size) {
    for (int k = 0; k < 2; ++k)
        if (code != nullptr && size == KNOWN[k].size &&
            std::memcmp(static_cast<const unsigned char*>(code) + 4, KNOWN[k].digest, 16) == 0)
            return k;
    return -1;
}

struct Tools {
    DxcCreateInstanceProc compiler = nullptr;
    DxcCreateInstanceProc signer = nullptr;
    std::wstring from;
};

inline bool file_exists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

inline bool load_from(const std::wstring& folder, Tools& tools) {
    if (folder.empty()) return false;
    std::wstring dir = folder;
    if (dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    if (!file_exists(dir + L"dxcompiler.dll")) return false;
    const HMODULE compiler = LoadLibraryExW((dir + L"dxcompiler.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!compiler) return false;
    tools.compiler = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(compiler, "DxcCreateInstance"));
    if (!tools.compiler) return false;
    // Signing is dxil.dll's job; DXC 2025+ can also validate/sign internally.
    tools.signer = tools.compiler;
    if (file_exists(dir + L"dxil.dll")) {
        if (const HMODULE dxil = LoadLibraryExW((dir + L"dxil.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
            if (const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxil, "DxcCreateInstance")))
                tools.signer = create;
        }
    }
    tools.from = dir;
    return true;
}

inline std::wstring sdk_folder() {
    wchar_t root[MAX_PATH] = L"";
    for (const DWORD view : {DWORD(RRF_SUBKEY_WOW6432KEY), DWORD(RRF_SUBKEY_WOW6464KEY)}) {
        DWORD size = sizeof(root);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", L"KitsRoot10",
                         RRF_RT_REG_SZ | view, nullptr, root, &size) == ERROR_SUCCESS &&
            root[0] != 0)
            break;
        root[0] = 0;
    }
    if (root[0] == 0) return L"";
    std::wstring bin = root;
    if (bin.back() != L'\\' && bin.back() != L'/') bin += L'\\';
    bin += L"bin\\";
    std::wstring best;
    unsigned long long best_version = 0;
    WIN32_FIND_DATAW found{};
    const HANDLE find = FindFirstFileW((bin + L"10.*").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE) return L"";
    do {
        unsigned int a = 0, b = 0, c = 0, d = 0;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            swscanf_s(found.cFileName, L"%u.%u.%u.%u", &a, &b, &c, &d) != 4)
            continue;
        const unsigned long long version = (static_cast<unsigned long long>(a) << 48) |
                                           (static_cast<unsigned long long>(b) << 32) |
                                           (static_cast<unsigned long long>(c) << 16) | d;
        const std::wstring folder = bin + found.cFileName + L"\\x64\\";
        if (version > best_version && file_exists(folder + L"dxcompiler.dll")) {
            best_version = version;
            best = folder;
        }
    } while (FindNextFileW(find, &found));
    FindClose(find);
    return best;
}

inline bool load(const std::wstring& folder, Tools& tools) {
    if (load_from(folder, tools)) return true;
    const std::wstring sdk = sdk_folder();
    return !sdk.empty() && load_from(sdk, tools);
}

inline bool replace_once(std::string& text, const std::string& a, const std::string& b) {
    const size_t at = text.find(a);
    if (at == std::string::npos || text.find(a, at + 1) != std::string::npos) return false;
    text.replace(at, a.size(), b);
    return true;
}

inline bool patch_dxil_text(std::string& t, char kind) {
    const std::string one = "float 1.000000e+00, i8 15)";
    if (kind == 'A') {
        // (1 - HUD alpha) * (1 - HUD shadow): transmittance multiplying the underlying scene.
        if (!replace_once(t, "  %1623 = call float @dx.op.dot3.f32(",
                          "  %fw.t = fmul fast float %1525, %1583\n  %1623 = call float @dx.op.dot3.f32("))
            return false;
        if (!replace_once(t, "  %1663 = extractvalue %dx.types.CBufRet.f32 %1087, 1\n",
                          "  %fw.t1 = phi float [ %fw.t, %1619 ], [ 1.000000e+00, %1299 ]\n"
                          "  %1663 = extractvalue %dx.types.CBufRet.f32 %1087, 1\n"))
            return false;
        // Glitch pass mixes its noise over the result by %1866.
        if (!replace_once(t, "  %1878 = fadd fast float %1875, %1681\n",
                          "  %1878 = fadd fast float %1875, %1681\n"
                          "  %fw.g = fsub fast float 1.000000e+00, %1866\n"
                          "  %fw.t2 = fmul fast float %fw.t1, %fw.g\n"))
            return false;
        const std::string joins = "  %1882 = phi float ";
        const size_t at = t.find(joins);
        if (at == std::string::npos || t.find(joins, at + 1) != std::string::npos) return false;
        const size_t end = t.find('\n', at);
        if (end == std::string::npos) return false;
        t.insert(end + 1, "  %fw.t3 = phi float [ 1.000000e+00, %0 ], [ %fw.t2, %1773 ], [ %fw.t1, %1678 ]\n");
        const std::string store =
            "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %2, i32 %28, i32 %29, i32 undef, float %2398, float %2399, float %2400, ";
        return replace_once(t, store + one,
                            "  %fw.c0 = fsub fast float 1.000000e+00, %fw.t3\n"
                            "  %fw.c = call float @dx.op.unary.f32(i32 7, float %fw.c0)\n" +
                                store + "float %fw.c, i8 15)");
    }
    // Tile with no HUD: write 0.0 coverage into alpha.
    const std::string store =
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %2, i32 %25, i32 %26, i32 undef, float %562, float %563, float %564, ";
    return replace_once(t, store + one, store + "float 0.000000e+00, i8 15)");
}

inline std::string dxc_error(IDxcOperationResult* result) {
    Microsoft::WRL::ComPtr<IDxcBlobEncoding> errors;
    if (!result || FAILED(result->GetErrorBuffer(&errors)) || !errors || errors->GetBufferSize() == 0) return "";
    std::string text(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    while (!text.empty() && (text.back() == 0 || text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text.substr(0, 300);
}

inline std::vector<unsigned char> rebuild(const Tools& tools, char kind, const void* code, size_t size, std::string& why) {
    using Microsoft::WRL::ComPtr;
    std::vector<unsigned char> made;
    ComPtr<IDxcLibrary> library;
    ComPtr<IDxcCompiler> compiler;
    ComPtr<IDxcAssembler> assembler;
    ComPtr<IDxcValidator> validator;
    if (!tools.compiler || !tools.signer ||
        FAILED(tools.compiler(CLSID_DxcLibrary, IID_PPV_ARGS(&library))) ||
        FAILED(tools.compiler(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) ||
        FAILED(tools.compiler(CLSID_DxcAssembler, IID_PPV_ARGS(&assembler))) ||
        FAILED(tools.signer(CLSID_DxcValidator, IID_PPV_ARGS(&validator)))) {
        why = "DXC interfaces unavailable";
        return made;
    }
    ComPtr<IDxcBlobEncoding> source, text_blob;
    if (FAILED(library->CreateBlobWithEncodingFromPinned(code, static_cast<UINT32>(size), 0, &source)) ||
        FAILED(compiler->Disassemble(source.Get(), &text_blob)) || !text_blob) {
        why = "disassembly failed";
        return made;
    }
    std::string text;
    text.reserve(text_blob->GetBufferSize());
    for (const char* p = static_cast<const char*>(text_blob->GetBufferPointer()),
                     *end = p + text_blob->GetBufferSize();
         p != end; ++p)
        if (*p != '\r' && *p != 0) text += *p;
    if (!patch_dxil_text(text, kind)) {
        why = "shader IR layout did not match";
        return made;
    }
    ComPtr<IDxcBlobEncoding> patched_blob;
    ComPtr<IDxcOperationResult> assembled;
    HRESULT status = E_FAIL;
    if (FAILED(library->CreateBlobWithEncodingFromPinned(text.data(), static_cast<UINT32>(text.size()), CP_UTF8, &patched_blob)) ||
        FAILED(assembler->AssembleToContainer(patched_blob.Get(), &assembled)) || !assembled ||
        FAILED(assembled->GetStatus(&status)) || FAILED(status)) {
        why = "assembly failed: " + dxc_error(assembled.Get());
        return made;
    }
    ComPtr<IDxcBlob> container;
    if (FAILED(assembled->GetResult(&container)) || !container || container->GetBufferSize() < 32) {
        why = "empty DXIL container";
        return made;
    }
    ComPtr<IDxcOperationResult> checked;
    status = E_FAIL;
    if (FAILED(validator->Validate(container.Get(), DxcValidatorFlags_InPlaceEdit, &checked)) || !checked ||
        FAILED(checked->GetStatus(&status)) || FAILED(status)) {
        why = "validation failed: " + dxc_error(checked.Get());
        return made;
    }
    const auto* bytes = static_cast<const unsigned char*>(container->GetBufferPointer());
    bool is_signed = false;
    for (int i = 4; i < 20; ++i) is_signed = is_signed || bytes[i] != 0;
    if (std::memcmp(bytes, "DXBC", 4) != 0 || !is_signed) {
        why = "shader container unsigned (place dxil.dll next to dxcompiler.dll)";
        return made;
    }
    made.assign(bytes, bytes + container->GetBufferSize());
    return made;
}

}  // namespace r2w::cp_hud_rebuild
