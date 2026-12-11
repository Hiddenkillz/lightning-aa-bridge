#pragma once
// TEST STUB of HuSession for tests/takeover_test.cpp: the real HeadUnit.cpp is compiled against this (no aasdk/TLS). It only reads the socket and
// keeps the "last received" time, which is all HeadUnit's takeover rule looks at.
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "../Config.h"
#include "../TouchFrame.h"
#include "../VideoParams.h"

class HuSession {
public:
    static long msNow() { static auto t0 = std::chrono::steady_clock::now(); return (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
    HuSession(const Config&, int fd) : fd_(fd) { last_rx_ms_ = msNow(); }
    void run() {
        running_ = true; char b[4096];
        while (running_) {
            pollfd p{fd_, POLLIN, 0}; const int r = ::poll(&p, 1, 100);
            if (r == 0) continue; if (r < 0) break;
            const ssize_t n = ::read(fd_, b, sizeof b); if (n <= 0) break;
            last_rx_ms_ = msNow();
        }
        running_ = false;
    }
    void stop() { running_ = false; if (fd_ >= 0) ::shutdown(fd_, SHUT_RDWR); }
    long msSinceLastRx() const { return msNow() - last_rx_ms_.load(); }
    using FrameSink = std::function<void(const uint8_t*, size_t, uint64_t)>;
    void setFrameSink(FrameSink) {}
    void setQueueDepth(std::function<size_t()>, size_t) {}
    void setVideoParams(const VideoParams&) {}
    void setVisibleWindow(int, int, int, int) {}
    void sendTouch(int, int, int) {}
    void sendKey(int, bool, bool) {}
    void sendTouchFrame(const TouchFrame&) {}
    void requestUiConfig(int, int, int, int) {}
    void setPhoneSensors(int, bool) {}
#ifdef AA_BRIDGE_DEBUG_SENSORS
    void setMotionOverride(int) {}
    void setGearOverride(int) {}
#endif
    void setVehicleSensorTypes(const std::vector<int>&) {}
    void setVehicleSensorCaps(const std::vector<int>&, const std::vector<int>&) {}
    void relayVehicleSensors(const std::string&) {}
    void sendNav(uint16_t, const std::string&) {}
    void sendMedia(uint16_t, const std::string&) {}
    void sendMic(uint64_t, const uint8_t*, size_t) {}
    void sendControl(uint16_t, const std::string&) {}
    std::function<void()> onUiConfigReply;
    std::function<void(uint16_t, const std::string&)> onNavMessage, onMediaMessage, onControlRaw;
    std::function<void()> onNavOpen, onMediaOpen;
    std::function<void(const std::string&)> onNavFocus;
    std::function<void(int, int)> onAudioStart;
    std::function<void(int)> onAudioStop;
    std::function<void(int, uint64_t, const uint8_t*, size_t)> onAudioData;
    std::function<void(bool)> onMicRequest;
private:
    int fd_;
    std::atomic<bool> running_{false};
    std::atomic<long> last_rx_ms_{0};
};
