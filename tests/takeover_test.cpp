// HeadUnit's phone-session takeover rule (port 5277), on real loopback sockets, with the real HeadUnit.cpp and a stub HuSession (tests/stubs/HuSession.h).
// Build (the stub must shadow the real HuSession.h, so HeadUnit.cpp is compiled from a copy of src/ with the stub in place):
//   T=$(mktemp -d) && cp -r src "$T/src" && cp tests/stubs/HuSession.h "$T/src/headunit/HuSession.h" &&
//   g++ -std=c++17 -O1 -pthread -I"$T/src" $(pkg-config --cflags gstreamer-1.0) tests/takeover_test.cpp "$T/src/headunit/HeadUnit.cpp" -o /tmp/takeover_test
// Clients use different loopback source addresses (127.0.0.2 = the phone, 127.0.0.3 = another client) to stand for different devices on the AP.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>
#include "headunit/HeadUnit.h"

void Compositor::pushPhoneFrame(const uint8_t*, size_t, uint64_t) {}
size_t Compositor::phoneQueueBytes() const { return 0; }

static int fails = 0;
#define CHECK(c, what) do { const bool ok_ = (c); std::cout << (ok_ ? "  ok   " : "  FAIL ") << what << std::endl; if (!ok_) ++fails; } while (0)
using Clock = std::chrono::steady_clock;
static long msSince(Clock::time_point t) { return (long)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); }

static int dial(const char* src, const char* dst = "127.0.0.1") {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in s{}; s.sin_family = AF_INET; ::inet_pton(AF_INET, src, &s.sin_addr);
    if (::bind(fd, (sockaddr*)&s, sizeof s) != 0) { ::close(fd); return -1; }
    sockaddr_in d{}; d.sin_family = AF_INET; d.sin_port = htons(5277); ::inet_pton(AF_INET, dst, &d.sin_addr);
    if (::connect(fd, (sockaddr*)&d, sizeof d) != 0) { ::close(fd); return -1; }
    return fd;
}
// true if the server closed this connection within `ms` (EOF / reset)
static bool closedWithin(int fd, int ms) {
    const auto t0 = Clock::now();
    while (msSince(t0) < ms) {
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, 50) > 0) { char b[64]; const ssize_t n = ::recv(fd, b, sizeof b, MSG_DONTWAIT); if (n <= 0) return true; }
    }
    return false;
}
// a phone that keeps talking (as a live session does: video, pings) until stopped
struct Talker {
    int fd; std::atomic<bool> on{true}; std::thread t;
    explicit Talker(int f) : fd(f), t([this] { while (on) { if (::send(fd, "x", 1, MSG_NOSIGNAL) <= 0) break; std::this_thread::sleep_for(std::chrono::milliseconds(150)); } }) {}
    void quiet() { on = false; if (t.joinable()) t.join(); }
    ~Talker() { quiet(); }
};

int main() {
    Config cfg; cfg.hu_listen_addr = "127.0.0.1";
    HeadUnit hu(cfg, nullptr);
    hu.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    std::cout << "== listener bound to the configured address only" << std::endl;
    { const int x = dial("127.0.0.2", "127.0.0.9"); CHECK(x < 0, "a connection to another local address (127.0.0.9) is refused"); if (x >= 0) ::close(x); }

    std::cout << "== live phone, another client connects" << std::endl;
    const int a = dial("127.0.0.2"); CHECK(a >= 0, "phone connects");
    { Talker ta(a);
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      const auto t0 = Clock::now(); const int b = dial("127.0.0.3"); CHECK(b >= 0, "other client gets a TCP connection");
      CHECK(closedWithin(b, 6000), "other client is refused (closed by the bridge)");
      const long ms = msSince(t0); CHECK(ms >= 3000 && ms <= 5000, "refused after the bounded hold (" + std::to_string(ms) + " ms)");
      CHECK(!closedWithin(a, 300), "the phone's session is untouched");
      ::close(b);

      std::cout << "== same phone reconnects (same address) while its old session still talks" << std::endl;
      const auto t1 = Clock::now(); const int a2 = dial("127.0.0.2"); CHECK(a2 >= 0, "phone reconnects");
      CHECK(closedWithin(a, 1500), "old session is closed by the bridge");
      CHECK(msSince(t1) < 1500, "at once (" + std::to_string(msSince(t1)) + " ms)");
      ta.quiet(); ::close(a);
      CHECK(!closedWithin(a2, 300), "the new session stays up");

      std::cout << "== phone freezes (silent), reconnects from a NEW address 1 s into the silence" << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(1000));     // a2 has been silent since it connected: ~1.3 s
      const auto t2 = Clock::now(); const int a3 = dial("127.0.0.4");
      CHECK(closedWithin(a2, 4000), "frozen session is replaced");
      const long w = msSince(t2); CHECK(w <= 2600, "once the old session reached 3 s of silence (waited " + std::to_string(w) + " ms)");
      CHECK(!closedWithin(a3, 500), "the new session stays up"); ::close(a2);

      std::cout << "== phone freezes for longer than 3 s, reconnects from another new address" << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(3200));
      const auto t3 = Clock::now(); const int a4 = dial("127.0.0.5");
      CHECK(closedWithin(a3, 1500), "silent session replaced"); CHECK(msSince(t3) < 1000, "at once (" + std::to_string(msSince(t3)) + " ms)");
      ::close(a3);

      std::cout << "== the phone dropped the connection itself, then connects from a new address" << std::endl;
      ::close(a4); std::this_thread::sleep_for(std::chrono::milliseconds(400));
      const auto t4 = Clock::now(); const int a5 = dial("127.0.0.6"); CHECK(a5 >= 0, "connects");
      CHECK(!closedWithin(a5, 800), "accepted (no session to protect)"); CHECK(msSince(t4) < 1500, "no hold");
      ::close(a5);
    }
    hu.stop();

    std::cout << "== hu_listen_addr not (yet) on any interface: IP_FREEBIND bind still works, nothing else is listening" << std::endl;
    { Config c2; c2.hu_listen_addr = "192.0.2.77"; HeadUnit h2(c2, nullptr); h2.start(); std::this_thread::sleep_for(std::chrono::milliseconds(200));
      const int x = dial("127.0.0.2"); CHECK(x < 0, "no listener on 127.0.0.1 (bound to the AP address only, not every interface)"); if (x >= 0) ::close(x); h2.stop(); }
    { Config c3; c3.hu_listen_addr = "0.0.0.0"; HeadUnit h3(c3, nullptr); h3.start(); std::this_thread::sleep_for(std::chrono::milliseconds(200));
      const int x = dial("127.0.0.2", "127.0.0.9"); CHECK(x >= 0, "hu_listen_addr=0.0.0.0: every interface (old behaviour)"); if (x >= 0) ::close(x); h3.stop(); }

    std::cout << (fails ? "takeover: " + std::to_string(fails) + " FAILED" : std::string("takeover: ALL PASSED")) << std::endl;
    return fails ? 1 : 0;
}
