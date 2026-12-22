// Cyberpunk 2077 offline optical shader inventory, C++17.
// Cache layout reference: dariulone/cyberpunk-vr-port 6f55ff2, tools/patchday/shader_pairs.py.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
using namespace std;
using U = uint64_t;
using Byte = unsigned char;
constexpr char cache[] = "shader_final.cache";

struct Mapping {
    const Byte *data = nullptr;
    size_t size;
    explicit Mapping(const fs::path& path) : size(fs::file_size(path)) {
        if (size < 80) throw runtime_error("Cache too short");
#ifdef _WIN32
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) throw runtime_error("Cannot open cache for reading");
        HANDLE mapping = CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
        CloseHandle(file);
        if (mapping) {
            data = static_cast<const Byte*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
            CloseHandle(mapping);
        }
#else
        int fd = open(path.c_str(),O_RDONLY);
        if (fd < 0) throw runtime_error("Cannot open cache");
        void *ptr = mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0);
        close(fd);
        if (ptr != MAP_FAILED) data = static_cast<const Byte*>(ptr);
#endif
        if (!data) throw runtime_error("Cannot map cache");
    }
    Mapping(const Mapping&) = delete;
    ~Mapping() {
#ifdef _WIN32
        UnmapViewOfFile(data);
#else
        munmap(const_cast<Byte*>(data),size);
#endif
    }
};
template<class T> T get(const Byte* p) { T v; memcpy(&v,p,sizeof v); return v; }
string id(U h) {
    ostringstream s;
    s << hex << setfill('0') << setw(16) << h;
    return s.str();
}
struct Hash {
    U fw = 14695981039346656037ull, vr = 1469598103934665603ull;
    uint32_t size = 0;
    string digest;
};
Hash identify(const Byte* p,uint32_t n) {
    Hash h;
    h.size=n;
    constexpr char digits[]="0123456789abcdef";
    for(unsigned i=4;i<20;++i) {
        h.digest+=digits[p[i]>>4];
        h.digest+=digits[p[i]&15];
    }
    for (uint32_t i=0;i<n;++i) {
        h.fw=(h.fw^p[i])*1099511628211ull;
        h.vr=(h.vr^p[i])*1099511628211ull;
    }
    return h;
}
struct Record { string name; U vs,ps; };
struct Cursor {
    const Byte* p;
    size_t left;
    const Byte* take(size_t n) {
        if(n>left) throw runtime_error("Truncated technique record");
        left-=n;
        auto start=p;
        p+=n;
        return start;
    }
    size_t length() {
        unsigned b=*take(1);
        size_t n=b&63;
        if(b&64) {
            unsigned shift=6;
            do {
                if(shift>20) throw runtime_error("Invalid name length");
                b=*take(1);
                n|=size_t(b&127)<<shift;
                shift+=7;
            } while(b&128);
        }
        if(n>16384) throw runtime_error("Oversized technique name");
        return n;
    }
};
vector<Record> techniques(const Mapping& file) {
    const auto footer=file.data+file.size-80;
    const U start=get<U>(footer), end=get<U>(footer+48);
    if(memcmp(footer+72,"RDHS",4) || end<=start || end>file.size-80)
        throw runtime_error("Unsupported RDHS footer or table range");
    Cursor c{file.data+start,end-start};
    vector<Record> result;
    while(c.left>16) {
        auto key=c.take(8);
        const size_t n=c.length();
        string name(reinterpret_cast<const char*>(c.take(n)),n);
        for(char& ch:name) if(static_cast<unsigned char>(ch)<32) ch=' ';
        auto fields=c.take(48);
        if(memcmp(key,fields,4) || memcmp(key+4,fields+44,4))
            throw runtime_error("Technique record ID mismatch");
        for(int i=0;i<2;++i) {
            unsigned count=get<uint32_t>(c.take(4));
            if(count>64) throw runtime_error("Unsupported technique list");
            c.take(count*8);
        }
        result.push_back({move(name),get<U>(fields+4),get<U>(fields+12)});
    }
    if(result.empty()) throw runtime_error("Empty technique table");
    return result;
}
struct Index {
    unordered_map<U,Hash> entries;
    set<U> ambiguous;
    size_t count=0;
    const Hash* find(U key) const {
        auto it=entries.find(key);
        return it==entries.end() || ambiguous.count(key) ? nullptr : &it->second;
    }
};
Index inventory(const Mapping& f) {
    Index result;
    size_t step=256ull<<20, next=step;
    for(size_t pos=20;pos<=f.size-32;) {
        const auto p=static_cast<const Byte*>(memchr(f.data+pos,'D',f.size-31-pos));
        if(!p) break;
        pos=size_t(p-f.data)+1;
        if(memcmp(p,"DXBC",4)) continue;
        uint32_t n=get<uint32_t>(p+24);
        if(n<=32 || n>=(16u<<20) || n>f.size-(pos-1) || get<uint32_t>(p-4)!=n) continue;
        U key=get<U>(p-20);
        Hash h=identify(p,n);
        auto [it,added]=result.entries.emplace(key,h);
        if(!added && it->second.fw!=h.fw) result.ambiguous.insert(key);
        ++result.count;
        pos+=n-1;
        if(pos>=next) {
            cout << "Scanned " << (pos>>20) << " MiB..." << endl;
            next=pos+step;
        }
    }
    if(!result.count) throw runtime_error("No DXBC entries found");
    return result;
}

struct Target { const char* label; U hash; bool vr,vertex,confirmed; };
constexpr Target targets[]={
    {"FW reticle PS",0x2bc195f5914f892b,false,false,true},
    {"FW glass PS",0x4e06662ffd634267,false,false,true},
    {"VR reticle PS",0xf683143f29acc3d1,true,false,true},
    {"VR reticle VS",0x1165f0ef2f8e8be5,true,true,true},
    {"VR scope glass A PS",0xb4d6a890cefeb6e6,true,false,true},
    {"VR scope glass B PS",0xd9444136ebdc3dd1,true,false,true},
    {"Trace candidate A PS",0xe1adfd9d43a5c977,false,false,false},
    {"Trace candidate B PS",0x549085667c6003e4,false,false,false},
    {"Trace reticle VS",0x30640892b0332af7,false,true,false},
    {"Trace shared VS",0xe23e7e5c87e942c6,false,true,false},
    {"Trace glass VS",0x729daa25423266fa,false,true,false}
};
string lower(string s) {
    for(char& c:s) if(c>='A' && c<='Z') c=char(c+32);
    return s;
}
string material(const string& name) {
    auto split=name.find(" compiledtechnique");
    return split==string::npos ? "" : name.substr(0,split);
}
bool optical(const string& name) {
    for(auto term:{"scope","reticle","collimat","reflex_sight","holo_sight","holographic_sight",
                   "gunsight","weapon_sight","on_weapon","red_dot","reddot","optic_","sight_","_sight"})
        if(name.find(term)!=string::npos) return true;
    return false;
}
string describe(const Hash& h) {
    return id(h.fw)+" / "+id(h.vr)+" / "+to_string(h.size)+" / "+h.digest;
}
string report(const Index& db,const vector<Record>& rows,const string& warning) {
    ostringstream out;
    out<<"Cyberpunk optical shader scan v1\nDXBC entries "<<db.count
       <<" | ambiguous keys "<<db.ambiguous.size()<<" | technique records "<<rows.size()<<"\n";
    if(!warning.empty()) out<<"WARNING: "<<warning<<". Hash matches only.\n";
    out<<"IDs below use FrameWarp / VR / bytes / DXBC digest\n";
    set<U> known,trace,vertices;
    for(auto t:targets) {
        bool found=false;
        for(auto& [key,h]:db.entries) {
            if((t.vr?h.vr:h.fw)!=t.hash) continue;
            out<<t.label<<" = "<<describe(h)<<"\n";
            found=true;
            if(t.vertex) vertices.insert(h.fw);
            else (t.confirmed?known:trace).insert(h.fw);
        }
        if(!found) out<<t.label<<" "<<id(t.hash)<<" = not found\n";
    }
    set<string> families;
    size_t resolved=0;
    for(const auto& r:rows) {
        auto ps=db.find(r.ps);
        if(!ps) continue;
        ++resolved;
        if(!known.count(ps->fw)) continue;
        auto family=material(lower(r.name));
        if(!family.empty()) families.insert(family);
        if(auto vs=db.find(r.vs)) vertices.insert(vs->fw);
    }
    out<<"Records with resolved PS "<<resolved<<" | seed materials "<<families.size()<<"\n";
    if(!rows.empty() && !resolved) out<<"WARNING: no PS keys resolved. Check the cache layout.\n";
    out<<"\nEvidence by technique. Family, name, shared VS and trace hits are unverified.\n";
    // One row per distinct technique and shader pair, strongest evidence first.
    map<pair<int,U>,set<string>> groups;
    map<U,string> details;
    for(const auto& r:rows) {
        auto ps=db.find(r.ps),vs=db.find(r.vs);
        auto name=lower(r.name);
        int rank=ps && known.count(ps->fw)?0:families.count(material(name))?1:
                 ps && trace.count(ps->fw)?2:optical(name)?3:vs && vertices.count(vs->fw)?4:5;
        if(rank==5) continue;
        if(!ps && (!r.ps || rank==4)) continue;
        if(ps) details[ps->fw]=describe(*ps);
        string v=vs?id(vs->fw)+" / "+id(vs->vr):"unresolved";
        groups[{rank,ps?ps->fw:0}].insert("VS "+v+" | "+r.name);
    }
    constexpr const char* reason[]={"exact PS","same material","trace PS","name","shared VS only"};
    for(const auto& [g,lines]:groups) {
        out<<"\n["<<reason[g.first]<<"] PS "<<(g.second?details.at(g.second):"unresolved")<<"\n";
        for(const auto& line:lines) out<<line<<'\n';
    }
    out<<"\nEND OF REPORT\n";
    return out.str();
}
fs::path locate(fs::path start) {
    if(fs::is_regular_file(start)) return start;
    for(int i=0;i<3;++i) {
        for(auto file:{start/cache,start/"engine"/cache})
            if(fs::is_regular_file(file)) return file;
        start=start.parent_path();
    }
    return {};
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    int status=0;
    try {
        fs::path home=fs::absolute(argv[0]).parent_path();
        auto path=locate(argc>1?fs::absolute(argv[1]):home);
        if(path.empty() && argc==1) path=locate(fs::current_path());
        if(path.empty()) throw runtime_error("Place the EXE in the game folder or drop engine/shader_final.cache onto it.");
        cout<<"Scanning shader cache (read only)..."<<endl;
        Mapping f(path);
        auto db=inventory(f);
        vector<Record> rows;
        string warning;
        try { rows=techniques(f); }
        catch(const runtime_error& e) { warning=e.what(); status=2; }
        auto text=report(db,rows,warning);
        auto pathOut=home/"Cyberpunk-Shader-Report.txt";
        ofstream out;
        for(auto dir:{home,fs::temp_directory_path()}) {
            pathOut=dir/"Cyberpunk-Shader-Report.txt";
            if(fs::exists(pathOut) && fs::equivalent(path,pathOut)) continue;
            out.open(pathOut,ios::binary|ios::trunc);
            if(out) break;
            out.clear();
        }
        if(!out.is_open()) throw runtime_error("Unable to create report. Run from a writable folder.");
        out<<text;
        out.close();
        if(!out) throw runtime_error("Cannot finish writing report");
        cout<<text.substr(0,text.find("\nEvidence"))<<flush;
        cout<<"Report saved to "<<pathOut.u8string()<<endl;
    } catch(const exception& e) {
        cerr<<"Scan failed: "<<e.what()<<endl;
        status=1;
    }
#ifdef _WIN32
    if(argc<3 || wstring(argv[2])!=L"--no-pause") {
        cout<<"Press Enter to close."<<endl;
        cin.get();
    }
#endif
    return status;
}
