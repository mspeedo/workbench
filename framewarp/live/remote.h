#pragma once
#include "host.h"
#include "pins.h"
#include <string>
#include <cstddef>
namespace fw_live::remote {
// Single producer and consumer. Publish command last, clear after reporting.
// Session IDs rotate on permission changes, including disable/re-enable.
struct Bus {
    volatile LONG live, connection, command;
    DWORD size;
    volatile LONG success, allowed;
    LONG reserved;
    volatile LONG revision;
    DWORD version, prior_version;
    char commit[41], prior[41], result[128], expected[41];
    unsigned char digest[32], pad;
    char host[65], spare[123];
    unsigned char data[1048576];
};
static_assert(offsetof(Bus,data)==512 && offsetof(Bus,digest)==291 && offsetof(Bus,host)==324);
inline std::atomic<int> connection{-1};
inline std::atomic<unsigned> session{0};
inline std::atomic<bool> running{false};
inline std::atomic<unsigned> desired{0};
inline unsigned counter=0;
inline void snapshot(Bus& b) {
    Lease read;
    InterlockedIncrement(&b.revision);
    b.version=read->version;
    b.prior_version=previous.api.version;
    memcpy(b.commit,read->commit,41);
    memcpy(b.prior,previous.api.commit,41);
    strcpy_s(b.result,message(status.load()));
    InterlockedIncrement(&b.revision);
}
inline void consume(HMODULE host,Bus& b,unsigned epoch) {
    const LONG op=InterlockedCompareExchange(&b.command,0,0);
    if (!op) return;
    Update u{epoch,b.data,b.size};
    memcpy(u.digest,b.digest,32);
    memcpy(u.commit,b.expected,41);
    bool success=false;
    if ((op==1 || op==2) && authorized(&u) && !busy.exchange(true)) {
        status.store(Result::loading);
        auto result=replace(host,op==2,&u);
        status.store(result);
        success=result==Result::loaded || result==Result::restored;
        snapshot(b);
        busy.store(false);
    } else snapshot(b);
    InterlockedExchange(&b.success,success);
    InterlockedExchange(&b.command,0);
}
inline void serve(HMODULE host,unsigned epoch) {
    unsigned id[4]{};
    if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(id),sizeof(id),BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return;
    wchar_t token[33]{},name[80]{},path[MAX_PATH]{};
    swprintf_s(token,L"%08x%08x%08x%08x",id[0],id[1],id[2],id[3]);
    swprintf_s(name,L"Local\\FrameWarpLive_%ls",token);
    DWORD len=GetModuleFileNameW(host,path,MAX_PATH);
    auto slash=len && len<MAX_PATH ? std::wcsrchr(path,L'\\') : nullptr;
    if (!slash) return;
    slash[1]=0;
    const std::wstring exe=std::wstring(path)+L"FrameWarpBridge.exe";
    auto args=L"\""+exe+L"\" --session "+token+L" --pid "+std::to_wstring(GetCurrentProcessId());
    HANDLE mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Bus),name);
    if (!mapping) return;
    auto b=GetLastError()==ERROR_ALREADY_EXISTS ? nullptr :
        static_cast<Bus*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Bus)));
    if (b) {
        session=id[0];
        b->allowed=generation.load()==epoch;
        strcpy_s(b->host,FW_HOST);
        snapshot(*b);
        InterlockedExchange(&b->live,1);
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,path,&si,&pi)) {
            CloseHandle(pi.hThread);
            while (desired.load()==epoch && WaitForSingleObject(pi.hProcess,100)==WAIT_TIMEOUT) {
                connection=b->connection;
                consume(host,*b,epoch);
                snapshot(*b);
            }
            InterlockedExchange(&b->live,0);
            if (WaitForSingleObject(pi.hProcess,1500)==WAIT_TIMEOUT)
                TerminateProcess(pi.hProcess,0);
            CloseHandle(pi.hProcess);
            if (b->connection>=4) connection=b->connection;
        }
        UnmapViewOfFile(b);
    }
    CloseHandle(mapping);
}
inline DWORD WINAPI worker(void* param) {
    HMODULE host=static_cast<HMODULE>(param);
    for (;;) {
        auto epoch=desired.load();
        if (epoch) {
            connection=0;
            serve(host,epoch);
            if (desired.load()==epoch && connection.load()<4) connection=6;
        }
        running=false;
        if (desired.load()==epoch || running.exchange(true)) break;
    }
    FreeLibraryAndExitThread(host,0);
}
inline void configure(bool enabled,bool updates) {
    generation=0;
    unsigned epoch=enabled ? ++counter : 0;
    if (enabled && updates) generation=epoch;
    desired=epoch;
    connection=enabled ? 0 : -1;
    if (!enabled || running.exchange(true)) return;
    HMODULE host=nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&gate),&host)) {
        HANDLE thread=CreateThread(nullptr,0,worker,host,0,nullptr);
        if (thread) { CloseHandle(thread); return; }
        FreeLibrary(host);
    }
    running=false;
    connection=6;
}
}
