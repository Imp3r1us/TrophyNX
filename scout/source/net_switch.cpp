// The console's HTTPS (net.h): libcurl (devkitPro's switch-curl, TLS through the system's ssl service).
#include "net.h"

#include <curl/curl.h>
#include <switch.h>

namespace net {

namespace {

struct Sink {
    std::string* body;
    size_t max;
};

std::function<bool()> g_tick;
bool g_cancelled = false;

int onProgress(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    if (!g_tick || g_tick()) return 0;
    g_cancelled = true;
    return 1;   // aborts the transfer
}

size_t onData(char* p, size_t size, size_t n, void* user) {
    Sink* s = static_cast<Sink*>(user);
    const size_t len = size * n;
    if (s->body->size() + len > s->max) return 0;   // aborts the transfer
    s->body->append(p, len);
    return len;
}

} // namespace

bool online(std::string& why) {
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) {
        why = "can't reach the network service (nifm)";
        return false;
    }
    NifmInternetConnectionStatus st {};
    const Result rc = nifmGetInternetConnectionStatus(nullptr, nullptr, &st);
    nifmExit();
    if (R_FAILED(rc) || st != NifmInternetConnectionStatus_Connected) {
        why = "the console isn't connected to the internet";
        return false;
    }
    return true;
}

void setTick(std::function<bool()> tick) { g_tick = std::move(tick); g_cancelled = false; }
bool cancelled() { return g_cancelled; }

static bool g_host_network = false;

void useHostNetwork(bool up) { g_host_network = up; }

Session::Session() {
    ok = g_host_network || (R_SUCCEEDED(socketInitializeDefault()) && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
}

Session::~Session() {
    if (g_host_network) return;
    curl_global_cleanup();
    socketExit();
}

bool get(const std::string& url, std::string& body, std::string& why, const std::vector<std::string>& headers,
         size_t max_bytes) {
    body.clear();
    CURL* c = curl_easy_init();
    if (!c) {
        why = "curl_easy_init failed";
        return false;
    }
    char err[CURL_ERROR_SIZE] = {0};
    Sink sink{&body, max_bytes};
    curl_slist* list = nullptr;
    for (const auto& h : headers) list = curl_slist_append(list, h.c_str());
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "TrophyNX/" APP_VERSION_STR);
    if (list) curl_easy_setopt(c, CURLOPT_HTTPHEADER, list);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");   // gzip / deflate, decoded by curl
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onData);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, err);
    if (g_tick) {
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
    }
    const CURLcode rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    if (list) curl_slist_free_all(list);
    if (rc != CURLE_OK) {
        why = std::string("download failed (") + (err[0] ? err : curl_easy_strerror(rc)) + "): " + url;
        return false;
    }
    if (status != 200) {
        why = "HTTP " + std::to_string(status) + " from " + url;
        return false;
    }
    return true;
}

} // namespace net
