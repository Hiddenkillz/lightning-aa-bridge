#pragma once
// Access-point password (WPA2 passphrase of the phone's Wi-Fi). Used by hostapd (scripts/aa-bridge-setup.sh) and sent to the phone over Bluetooth
// (BtBootstrap). Both sides MUST end up with the same value, so both follow the same rules (keep them in step with the setup script):
//   1. A configured ap_password wins, unless it is empty or the old public default "aabridgepass" (shipped in every image up to v0.65).
//   2. Otherwise the password stored in /var/lib/aa-bridge/ap_password (data partition, mode 0600) is used.
//   3. If there is none yet, a random 16-character one is generated ONCE and stored there. Creation is atomic and race-free (temp file + link(2),
//      which never replaces an existing file): whichever of the daemon and the setup script comes first wins, the other reads the winner's file.
//   4. If the data partition is not writable, /run/aa-bridge/ap_password is used the same way (good for this boot only).
// The password itself is never logged.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

namespace appass {

static constexpr const char* kPublicDefault = "aabridgepass";
static constexpr const char* kStorePath = "/var/lib/aa-bridge/ap_password";
static constexpr const char* kRunPath = "/run/aa-bridge/ap_password";

// WPA2 passphrase: 8..63 printable ASCII characters
inline bool valid(const std::string& s) {
    if (s.size() < 8 || s.size() > 63) return false;
    for (unsigned char ch : s) if (ch < 0x20 || ch > 0x7e) return false;
    return true;
}

inline std::string stripCr(std::string s) { while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back(); return s; }

inline bool readFirstLine(const std::string& path, std::string& out) {
    std::ifstream f(path); if (!f) return false;
    std::string s; std::getline(f, s); out = stripCr(s); return true;
}

// 16 characters from [A-Za-z0-9] (about 95 bits), from /dev/urandom with rejection sampling (no modulo bias). Empty on failure.
inline std::string generate(size_t n = 16) {
    static const char kSet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return std::string();
    std::string out;
    unsigned char buf[64];
    while (out.size() < n) {
        const ssize_t k = ::read(fd, buf, sizeof buf);
        if (k <= 0) { if (k < 0 && errno == EINTR) continue; out.clear(); break; }
        for (ssize_t i = 0; i < k && out.size() < n; ++i) if (buf[i] < 248) out.push_back(kSet[buf[i] % 62]);   // 248 = 4 * 62
    }
    ::close(fd);
    return out;
}

struct Result {
    std::string password;   // empty = none available (nothing could be stored)
    std::string what;       // for the log: where it came from (never the password itself)
};

// Use (or atomically create) the generated password at `path`. `created` tells the caller whether this call generated it.
inline bool storedAt(const std::string& path, std::string& out, bool& created, std::string& why) {
    created = false;
    std::string cur;
    const bool exists = readFirstLine(path, cur);
    if (exists && valid(cur)) { ::chmod(path.c_str(), 0600); out = cur; return true; }
    const size_t sl = path.rfind('/');
    if (sl != std::string::npos && sl > 0) ::mkdir(path.substr(0, sl).c_str(), 0755);   // normally there already (then left as it is); the file itself is 0600
    const std::string pw = generate();
    if (pw.size() != 16) { why = "no random source"; return false; }
    const std::string tmp = path + ".tmp." + std::to_string((long)::getpid());
    ::unlink(tmp.c_str());
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) { why = std::string("cannot create ") + tmp + ": " + strerror(errno); return false; }
    ::fchmod(fd, 0600);                                                   // umask-proof
    const std::string line = pw + "\n";
    const bool wr = ::write(fd, line.data(), line.size()) == (ssize_t)line.size() && ::fsync(fd) == 0;
    ::close(fd);
    if (!wr) { ::unlink(tmp.c_str()); why = "write failed"; return false; }
    if (exists) {                                                         // present but unusable (empty / damaged): replace it
        if (::rename(tmp.c_str(), path.c_str()) != 0) { ::unlink(tmp.c_str()); why = std::string("rename failed: ") + strerror(errno); return false; }
    } else {
        const int r = ::link(tmp.c_str(), path.c_str());                 // never replaces: if the setup script got there first, its file stays
        const int e = errno;
        ::unlink(tmp.c_str());
        if (r != 0 && e != EEXIST) { why = std::string("link failed: ") + strerror(e); return false; }
    }
    if (sl != std::string::npos && sl > 0) { const int dfd = ::open(path.substr(0, sl).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (dfd >= 0) { ::fsync(dfd); ::close(dfd); } }
    std::string got;
    if (!readFirstLine(path, got) || !valid(got)) { why = "stored file unreadable"; return false; }
    created = got == pw;
    out = got;
    return true;
}

inline Result resolve(const std::string& configured, const std::string& store = kStorePath, const std::string& fallback = kRunPath) {
    const std::string c = stripCr(configured);
    if (!c.empty() && c != kPublicDefault) return {c, "configured ap_password"};
    const std::string reason = c.empty() ? "ap_password not set" : "ap_password is the old public default";
    std::string pw, why; bool created = false;
    if (storedAt(store, pw, created, why))
        return {pw, reason + (created ? ": generated a random password, stored in " : ": using the generated password stored in ") + store};
    std::string why2;
    if (!fallback.empty() && storedAt(fallback, pw, created, why2))
        return {pw, reason + ": " + store + " not usable (" + why + "); " + (created ? "generated a random password for this boot in " : "using the password for this boot in ") + fallback};
    return {std::string(), reason + ": NO password available (" + why + (why2.empty() ? "" : "; " + why2) + ")"};
}

}  // namespace appass
