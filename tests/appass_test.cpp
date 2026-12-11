// Host test for src/ApPassword.h (AP password: configured wins, otherwise one generated password, stored once and reused).
//   g++ -std=c++17 -O1 -Isrc tests/appass_test.cpp -o /tmp/appass_test && /tmp/appass_test
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include "../src/ApPassword.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::cerr << "FAIL line " << __LINE__ << ": " #c << std::endl; } } while (0)

static std::string slurp(const std::string& p) { std::ifstream f(p); std::string s; std::getline(f, s); return s; }
static int modeOf(const std::string& p) { struct stat st{}; return ::stat(p.c_str(), &st) == 0 ? (int)(st.st_mode & 0777) : -1; }

int main() {
    char tpl[] = "/tmp/appass-XXXXXX"; const std::string d = ::mkdtemp(tpl);
    const std::string store = d + "/lib/ap_password", run = d + "/run/ap_password";
    ::mkdir((d + "/lib").c_str(), 0755);
    ::umask(0);                                                                   // a permissive umask must not leak into the file mode

    // configured password wins, no file is touched
    auto r = appass::resolve("MyOwnSecret99", store, run);
    CHECK(r.password == "MyOwnSecret99"); CHECK(r.what.find("configured") != std::string::npos); CHECK(::access(store.c_str(), F_OK) != 0);
    CHECK(appass::resolve("MyOwnSecret99\r", store, run).password == "MyOwnSecret99");   // CRLF config: same value as the setup script reads

    // empty -> generated once, 16 chars [A-Za-z0-9], mode 0600, never in the log line
    r = appass::resolve("", store, run);
    CHECK(r.password.size() == 16);
    for (char ch : r.password) CHECK(isalnum((unsigned char)ch));
    CHECK(slurp(store) == r.password); CHECK(modeOf(store) == 0600);
    CHECK(r.what.find(r.password) == std::string::npos); CHECK(r.what.find("generated a random password") != std::string::npos);
    const std::string first = r.password;

    // reused after that (also for the old public default)
    r = appass::resolve("", store, run); CHECK(r.password == first); CHECK(r.what.find("using the generated password") != std::string::npos);
    r = appass::resolve("aabridgepass", store, run); CHECK(r.password == first); CHECK(r.what.find("old public default") != std::string::npos);
    r = appass::resolve("aabridgepass\r", store, run); CHECK(r.password == first);

    // a file another process created first is used as is (the setup script won the race), and a loose mode is tightened
    { std::ofstream f(store); f << "ScriptMade1234XY\n"; } ::chmod(store.c_str(), 0644);
    r = appass::resolve("", store, run); CHECK(r.password == "ScriptMade1234XY"); CHECK(modeOf(store) == 0600);

    // a damaged file (too short / empty) is replaced by a fresh password
    { std::ofstream f(store); f << "abc\n"; }
    r = appass::resolve("", store, run); CHECK(r.password.size() == 16 && r.password != "abc"); CHECK(slurp(store) == r.password);
    { std::ofstream f(store); } r = appass::resolve("", store, run); CHECK(r.password.size() == 16);

    // store directory not writable -> the /run fallback, then reused
    const std::string bad = "/proc/appass-no-such-dir/ap_password";
    r = appass::resolve("", bad, run); CHECK(r.password.size() == 16); CHECK(slurp(run) == r.password); CHECK(modeOf(run) == 0600);
    CHECK(r.what.find("for this boot") != std::string::npos);
    const std::string boot = r.password; CHECK(appass::resolve("", bad, run).password == boot);
    // nothing writable at all -> empty, with a reason
    r = appass::resolve("", bad, "/proc/appass-no/x"); CHECK(r.password.empty()); CHECK(r.what.find("NO password") != std::string::npos);

    // two generators racing (fork): both end up with the same password
    {
        const std::string rs = d + "/race/ap_password"; ::mkdir((d + "/race").c_str(), 0755);
        int pfd[2]; if (::pipe(pfd) != 0) return 2;
        const pid_t pid = ::fork();
        if (pid == 0) { auto x = appass::resolve("", rs, ""); (void)!::write(pfd[1], x.password.data(), x.password.size()); _exit(0); }
        auto y = appass::resolve("", rs, ""); char buf[64] = {0}; ::close(pfd[1]); ssize_t n = ::read(pfd[0], buf, sizeof buf - 1); (void)n;
        int st = 0; ::waitpid(pid, &st, 0);
        CHECK(y.password == std::string(buf)); CHECK(slurp(rs) == y.password);
    }
    CHECK(appass::valid("12345678") && !appass::valid("1234567") && !appass::valid(std::string(64, 'a')) && appass::valid(std::string(63, 'a')));

    std::string cmd = "rm -rf " + d; (void)!::system(cmd.c_str());
    std::cout << (fails ? "appass: FAILED" : "appass: ALL PASSED") << std::endl;
    return fails ? 1 : 0;
}
