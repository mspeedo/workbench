#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <atomic>
#include <cstring>
#pragma comment(lib,"bcrypt.lib")

namespace fw_live {
inline std::atomic<unsigned> generation{0};
struct Update {
    unsigned epoch;
    const unsigned char* data;
    DWORD size;
    unsigned char digest[32];
    char commit[41];
};
inline bool authorized(const Update* update) {
    return !update || (update->epoch && update->epoch==generation.load());
}
struct LockedImage {
    HANDLE handle=INVALID_HANDLE_VALUE;
    void close() {
        if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle);
        handle=INVALID_HANDLE_VALUE;
    }
    ~LockedImage() { close(); }
    bool stage(const wchar_t* path,const Update& u) {
        if (!u.size || u.size>1048576 || u.commit[40]) return false;
        HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) return false;
        DWORD bytes=0;
        bool ok=WriteFile(file,u.data,u.size,&bytes,nullptr) && bytes==u.size;
        CloseHandle(file);
        // Keep the exact checked shadow file read-locked through LoadLibraryEx.
        handle=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        BCRYPT_ALG_HANDLE alg=nullptr;
        BCRYPT_HASH_HANDLE hash=nullptr;
        unsigned char buf[16384],digest[32]{};
        ok=ok && handle!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(handle,&info)
            && !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            && !info.nFileSizeHigh && info.nFileSizeLow==u.size
            && BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0
            && BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)==0;
        for (DWORD remaining=u.size;ok && remaining;remaining-=bytes) {
            ok=ReadFile(handle,buf,sizeof(buf),&bytes,nullptr) && bytes && bytes<=remaining
                && BCryptHashData(hash,buf,bytes,0)==0;
        }
        ok=ok && BCryptFinishHash(hash,digest,sizeof(digest),0)==0 && !std::memcmp(digest,u.digest,32);
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg,0);
        if (!ok) { close(); DeleteFileW(path); }
        return ok;
    }
};
}
