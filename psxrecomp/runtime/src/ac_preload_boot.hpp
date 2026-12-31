#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <iterator>
#include <vector>
#include <filesystem>
#include <fstream>
#include <string>
#ifdef __linux__
#include <sys/stat.h>
#endif

namespace AcPreload {
#ifdef _WIN32
inline constexpr char moduleExtension[] = ".dll";
#else
inline constexpr char moduleExtension[] = ".so";
#endif

// Native filesystem paths stay wide on Windows. The runtime's narrow C
// interfaces take UTF-8, including the file hash and overlay loader.
inline std::string pathBytes(const std::filesystem::path& path) {
#ifdef _WIN32
    const auto bytes = path.u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
#else
    return path.string();
#endif
}

// Setup wrote this receipt only after checking every selected module. Verify
// the eleven opening pairs again in the active cache. This is a scheduling
// hint for one identical capture, never permission to load or run code.
template<class FileHash>
uint64_t prepared_intro(const std::filesystem::path& folder, FileHash sha256) {
    namespace fs = std::filesystem;
    if (folder.empty() || !folder.is_absolute()) return 0;
    std::error_code ec;
    const auto regular = [&](const fs::path& path) {
        return fs::is_regular_file(fs::symlink_status(path, ec)) && !ec;
    };
    const auto marker = folder / "ac1-intro-v1.ready";
    if (!regular(marker) || fs::file_size(marker, ec) > 2048 || ec) return 0;
    std::ifstream in(marker, std::ios::binary);
    std::string line, previous;
    if (!std::getline(in, line) || line != "892F5D27646FEC74") return 0;
    for (unsigned i = 0; i < 11; ++i) {
        if (!std::getline(in, line) || line.size() != 147 || line[17] != ' ' ||
            line[82] != ' ') return 0;
        const std::string key = line.substr(0, 17);
        const char* prefix = i == 0 ? "00002000_" : i < 6 ? "00017000_" : "0002A000_";
        if (key.compare(0, 9, prefix) || key <= previous ||
            key.find_first_not_of("0123456789ABCDEF", 9) != std::string::npos) return 0;
        previous = key;
        const auto parent = i == 0 ? folder / "seg-kuseg" : folder;
        if (!fs::is_directory(fs::symlink_status(parent, ec)) || ec) return 0;
        for (unsigned part = 0; part < 2; ++part) {
            const auto path = parent / (key + (part ? ".ranges" : moduleExtension));
            char digest[65] = {};
            if (!regular(path) || !sha256(pathBytes(path).c_str(), digest) ||
                line.compare(part ? 83 : 18, 64, digest)) return 0;
        }
    }
    if (std::getline(in, line) || !in.eof() || in.bad()) return 0;
    return UINT64_C(0x892F5D27646FEC74);
}
// A setup-side list of per-mission outputs, never executable data.
// An entry is a scheduling hint only. The loader still checks live ranges.
struct MissionTable {
    std::array<std::vector<std::string>,51> files{};
    std::filesystem::path folder;
    unsigned revision=10;
    bool accepts(unsigned disc,unsigned request) const {
        if (revision!=disc || request>=files.size()) return false;
        return (disc==10 && request!=16 && request!=29 && request!=39) ||
               (disc==11 && request==0) ||
               (disc==12 && (request<=17 || (request>=21 && request<=33))) ||
               (disc==13 && request<=32) ||
               (disc==14 && (request==0 || (request>=21 && request<=32)));
    }
    // Restrict new builds only. Keep all verified existing pairs eligible
    // for preparation on the same visit, including earlier full builds.
    struct CombatPriority {
        std::string shared, pilot, mission;
        std::vector<std::vector<std::string>> routes{};
        bool empty() const { return shared.empty() && routes.empty(); }
        bool includes(unsigned request,const std::string& key) const {
            if (!routes.empty())
                return request<routes.size() && std::binary_search(routes[request].begin(),routes[request].end(),key);
            return empty() || key==shared || key==(request==0 ? pilot : mission);
        }
    } priority;
    template<class Hash> bool focus(const std::filesystem::path& list,Hash sha256) {
        if (revision==12 || revision==13 || revision==14) {
            MissionTable focused;
            if (folder.empty() || !focused.load(folder,sha256,false,revision==14 ? 13 : revision,true)) return false;
            for (unsigned i=0;i<files.size();++i)
                if (!std::includes(files[i].begin(),files[i].end(),
                                   focused.files[i].begin(),focused.files[i].end())) return false;
            priority.routes.assign(std::make_move_iterator(focused.files.begin()),
                                   std::make_move_iterator(focused.files.end()));
            return true;
        }
        namespace fs=std::filesystem;
        std::error_code ec;
        char digest[65]={};
        if (!fs::is_regular_file(fs::symlink_status(list,ec)) || ec ||
            fs::file_size(list,ec)!=216 || ec || !sha256(pathBytes(list).c_str(),digest) ||
            std::string(digest)!="f229c209b24cb53f52dfae673a1c67e4b305954644b27229a63d01c4c67d8b7b") return false;
        std::ifstream in(list,std::ios::binary);
        std::vector<std::string> keys;
        std::string key;
        while (std::getline(in,key)) {
            if (key.size()!=17 || (!keys.empty() && key<=keys.back()) ||
                !std::binary_search(files[0].begin(),files[0].end(),key)) return false;
            keys.push_back(key);
        }
        if (!in.eof() || in.bad() || keys.size()!=12) return false;
        // The manifest digest pins both the order and values. Match the
        // offline planner's shared 58000, pilot 5B000 and mission 67000
        // primaries. Membership in files[request] is still required.
        priority={keys[1],keys[3],keys[8]};
        return true;
    }
    template<class Hash> bool load(const std::filesystem::path& path,Hash sha256,bool pilot=false,
                                  unsigned title=10,bool focused=false) {
        namespace fs=std::filesystem;
        *this={};
        std::error_code ec;
        const bool project=title==12;
        // Setup reads only the verified Disc 1 track. The mounted drive
        // restricts the resulting Master schedule at selection time.
        const bool master=title==13;
        if ((title!=10 && !project && !master) || (pilot && title!=10) || (focused && title==10)) return false;
        auto file=path/(master ? (focused ? "moa-missions-v1.focus" : "moa-missions-v1.plan") :
                        project ? (focused ? "pp-missions-v1.focus" : "pp-missions-v1.plan") :
                        pilot ? "ac1-us11-pilot-v1.plan" : "ac1-missions-v3.plan");
        char digest[65]={};
        if (path.empty() || !path.is_absolute() || fs::canonical(path,ec)!=path || ec ||
            !fs::is_regular_file(fs::symlink_status(file,ec)) || ec ||
            fs::file_size(file,ec)>65536 || ec || !sha256(pathBytes(file).c_str(),digest)) return false;
        // Keep accepting the previously shipped v3 list until the user
        // refreshes setup. Both generations are pinned independently.
        const bool previousList=std::string(digest)=="e3bd316fd5ce588c7778b4c4a98074b6c54080b106ad5e1ab314ba6609cd08b4";
        if (master) {
            if (std::string(digest)!=(focused ?
                "270a71664d398c5894a21bcf14ff819c6de3b413a9a66466103ab342d024ed69" :
                "a2ff1885798ea92706c43ad1d454bbade65b5b336ad127ca0ecd54262c0854eb")) return false;
        } else if (project) {
            if (std::string(digest)!=(focused ?
                "ba56ba72732114c508bafdbfd6f880d9a3b4360ee3e276301a525dcbc7e592cf" :
                "472cc244a215b01c6fa75a4187fda098ff809a72b0cd04a41b3986344b15d7dd")) return false;
        } else if (pilot) {
            if (std::string(digest)!="5007ee94bce49f92101ce28d02cfa0f9e1f5111cf4d0b5db6ec5e84873129d06") return false;
        } else if (!previousList && std::string(digest)!="c37cbdccc13eaf1b580131fc4fa60b2fefa7c0ff26c62110f0c833e02543a269") return false;
        std::ifstream input(file,std::ios::binary);
        unsigned count=0, previous=0;
        std::string line;
        while (std::getline(input,line)) {
            auto space=line.find(' ');
            if ((space!=1 && space!=2) || line.size()!=space+18 ||
                line[0]<'0' || line[0]>'9' || (space==2 && (line[0]=='0' || line[1]<'0' || line[1]>'9'))) return false;
            unsigned number=line[0]-'0';
            if (space==2) number=10*number+line[1]-'0';
            if (number>=files.size() || number<previous ||
                (master ? number>32 : project ? (number>17 && (number<21 || number>33)) :
                           (number==16 || number==29 || number==39)))
                return false;
            previous=number;
            std::string key=line.substr(space+1);
            if (key[8]!='_' || key.substr(0,8).find_first_not_of("0123456789ABCDEF")!=std::string::npos ||
                key.find_first_not_of("0123456789ABCDEF",9)!=std::string::npos ||
                files[number].size()>=80 || (!files[number].empty() && files[number].back()>=key))
                return false;
            files[number].push_back(std::move(key));
            ++count;
        }
        if (!input.eof() || input.bad()) return false;
        if (master) {
            if (count!=(focused ? 132u : 538u)) return false;
            revision=13;
            for (unsigned i=0;i<=32;++i)
                if (files[i].empty() || (focused && files[i].size()!=4)) return false;
        } else if (project) {
            if (count!=(focused ? 99u : 394u)) return false;
            revision=12;
            for (unsigned i=0;i<files.size();++i) {
                if (accepts(revision,i)==files[i].empty()) return false;
                if (focused && !files[i].empty() && files[i].size()!=(i==0 ? 5u : i<21 ? 4u : 2u))
                    return false;
            }
        } else if (pilot) {
            if (count!=60 || files[0].size()!=60) return false;
            revision=11;
        } else if (count!=(previousList?2712u:2716u) || files[0].size()!=(previousList?59u:60u) ||
                   files[30].size()!=(previousList?55u:58u)) return false;
        folder=path;
        return true;
    }
    // Scheduling hint only. The loader still validates the actual pair on use.
    // On Linux a single non-following lookup gives both type and length.
    static uint64_t regularBytes(const std::filesystem::path& path) {
#ifdef __linux__
        struct stat info;
        if (::lstat(path.c_str(),&info)!=0 || !S_ISREG(info.st_mode) || info.st_size<=0) return 0;
        return static_cast<uint64_t>(info.st_size);
#else
        namespace fs=std::filesystem;
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec) return 0;
        const auto size=fs::file_size(path,ec);
        return ec ? 0 : size;
#endif
    }
    unsigned missing(unsigned request) const {
        if (folder.empty() || !accepts(revision,request)) return 0;
        unsigned count=0;
        for (const auto& key:files[request]) {
            if (!priority.includes(request,key)) continue;
            if (!regularBytes(folder/(key+moduleExtension)) || !regularBytes(folder/(key+".ranges"))) ++count;
        }
        return count;
    }
};

} // namespace AcPreload
