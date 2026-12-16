#include "client.hpp"
#include "recomp/rl_retroachievements.h"
#include <chrono>
#include <cstring>
#include <future>
#include <list>
#include <utility>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace Achievements {
#ifdef _WIN32
static char key[] = "AC1Recomp/RetroAchievements";
Account account() {
    PCREDENTIALA c = nullptr;
    if (!CredReadA(key, CRED_TYPE_GENERIC, 0, &c)) return {};
    Account a{c->UserName, std::string((char*)c->CredentialBlob, c->CredentialBlobSize)};
    CredFree(c);
    return a;
}
bool remember(const rc_client_user_t& user) {
    CREDENTIALA c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = key;
    c.UserName = const_cast<char*>(user.username);
    c.CredentialBlob = (BYTE*)user.token;
    c.CredentialBlobSize = (DWORD)strlen(user.token);
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteA(&c, 0) != 0;
}
bool forget() {
    return CredDeleteA(key, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
#else
static std::filesystem::path token_path() {
    const char* home = getenv("HOME");
    const char* cfg = getenv("XDG_CONFIG_HOME");
    std::filesystem::path base;
    if (cfg && *cfg == '/') base = cfg;
    else if (home && *home == '/') base = std::filesystem::path(home) / ".config";
    else return {};
    return base / "AC1Recomp" / "ra-token";
}
Account account() {
    Account a;
    auto path = token_path();
    struct stat st{};
    if (lstat(path.c_str(), &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() ||
        (st.st_mode & 077) || st.st_size > 4096) return {};
    std::ifstream f(path);
    if (!std::getline(f, a.username) || !std::getline(f, a.token)) return {};
    return a;
}
bool remember(const rc_client_user_t& user) {
    auto path = token_path();
    std::error_code ec;
    if (path.empty()) return false;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    auto temp = path.string() + ".XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0) return false;
    std::string data = std::string(user.username) + "\n" + user.token + "\n";
    bool ok = write(fd, data.data(), data.size()) == (ssize_t)data.size();
    if (close(fd) || !ok || rename(temp.c_str(), path.c_str())) {
        unlink(temp.c_str());
        return false;
    }
    return true;
}
bool forget() { return !unlink(token_path().c_str()) || errno == ENOENT; }
#endif

struct Reply {
    std::string body;
    int code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
};
static constexpr size_t limit = 16 * 1024 * 1024;
#ifdef _WIN32
struct Handle {
    HINTERNET h;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
#else
static size_t receive(char* data, size_t size, size_t count, void* buf) {
    auto& out = *static_cast<std::string*>(buf);
    if (size * count > limit - out.size()) return 0;
    out.append(data, size * count);
    return size * count;
}
#endif

static Reply request(std::string url, std::string data, std::string agent) {
    Reply reply;
    const std::string origin = "https://retroachievements.org";
    if (url.find(origin + "/") != 0) return reply;
#ifdef _WIN32
    std::wstring ua(agent.begin(), agent.end()), path(url.begin()+origin.size(), url.end());
    Handle session{WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0)};
    if (!session.h) return {};
    WinHttpSetTimeouts(session.h, 5000, 5000, 8000, 10000);
    Handle conn{WinHttpConnect(session.h, L"retroachievements.org", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!conn.h) return {};
    Handle req{WinHttpOpenRequest(conn.h, data.empty() ? L"GET" : L"POST", path.c_str(),
                                  nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE)};
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!req.h || !WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))) return {};
    if (!WinHttpSendRequest(req.h, L"Content-Type: application/x-www-form-urlencoded", -1L,
                            data.data(), (DWORD)data.size(), (DWORD)data.size(), 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) return {};
    DWORD length = sizeof(reply.code);
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &reply.code, &length, nullptr)) return {};
    for (;;) {
        char block[8192];
        DWORD n = 0;
        if (!WinHttpReadData(req.h, block, sizeof(block), &n) || reply.body.size()+n > limit) return {};
        if (!n) break;
        reply.body.append(block, n);
    }
#else
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (init != CURLE_OK) return {};
    auto* c = curl_easy_init();
    if (!c) return {};
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, agent.c_str());
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &reply.body);
    if (!data.empty()) curl_easy_setopt(c, CURLOPT_POSTFIELDS, data.c_str());
    if (curl_easy_perform(c) == CURLE_OK) {
        long code = 0;
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
        reply.code = (int)code;
    } else reply.body.clear();
    curl_easy_cleanup(c);
#endif
    return reply;
}

// Only transport runs off-thread. Deliver callbacks on the client owner thread.
struct Pending {
    std::future<Reply> result;
    rc_client_server_callback_t callback;
    void* data;
    rl_ra_http_done_fn complete = nullptr;
};
static std::list<Pending> pending;
static rc_client_t* active = nullptr;
static void send(const rc_api_request_t* req, rc_client_server_callback_t cb, void* data, rc_client_t* client) {
    char clause[128]{};
    rc_client_get_user_agent_clause(client, clause, sizeof(clause));
#ifdef _WIN32
    std::string ua = "AC1Recomp/" AC1_VERSION " (Windows) ";
#else
    std::string ua = "AC1Recomp/" AC1_VERSION " (Linux) ";
#endif
    try {
        pending.push_back({std::async(std::launch::async, request, std::string(req->url),
                           std::string(req->post_data ? req->post_data : ""), ua + clause), cb, data});
    } catch (...) {
        rc_api_server_response_t err{"", 0, RC_API_SERVER_RESPONSE_CLIENT_ERROR};
        cb(&err, data);
    }
}
// Use the same HTTPS-only transport for the library's game requests.
extern "C" int rl__ra_http_builtin_usable(void) { return 1; }
extern "C" void rl__ra_http_builtin(const char* url, const char* form, const char*,
                                    const char* agent, rl_ra_http_done_fn done, void* token, void*) {
    try {
        pending.push_back({std::async(std::launch::async, request, std::string(url),
                          std::string(form ? form : ""), std::string(agent)), nullptr, token, done});
    } catch (...) {
        done(token, -1, "", 0);
    }
}
void pump() {
    for (auto i = pending.begin(); i != pending.end();) {
        if (i->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++i; continue; }
        auto item = std::move(*i);
        i = pending.erase(i);
        Reply reply;
        try { reply = item.result.get(); } catch (...) {}
        rc_api_server_response_t response{reply.body.c_str(), reply.body.size(), reply.code};
        if (item.complete) item.complete(item.data, reply.code, reply.body.data(), reply.body.size());
        else item.callback(&response, item.data);
    }
}
void shutdown() {
    while (!pending.empty()) {
        pending.front().result.wait();
        pump();
    }
    if (active) rc_client_destroy(active);
    active = nullptr;
}
rc_client_t* create(rc_client_read_memory_func_t read) {
    shutdown();
    active = rc_client_create(read, send);
    if (active) {
        rc_client_set_hardcore_enabled(active, 0);
        rc_client_set_allow_background_memory_reads(active, 0);
    }
    return active;
}
}
