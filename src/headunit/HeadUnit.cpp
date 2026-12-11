#include "HeadUnit.h"
#include "HuSession.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>

class HeadUnit::Impl {
public:
    Impl(const Config& c, std::shared_ptr<Compositor> comp) : cfg_(c), comp_(std::move(comp)) {}

    void start() {
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        int one = 1; setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        // Only the access point's own address (where the phone is told to connect): not the home-network station, not USB. IP_FREEBIND lets the bind succeed
        // before the setup script has put the address on the AP interface (it runs after us); connections arrive once it is there. Any problem with the
        // configured address falls back to every interface (the old behaviour) rather than leaving the phone without a listener.
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(kPort); a.sin_addr.s_addr = htonl(INADDR_ANY);
        std::string where = "every interface"; bool bound = false;
        const std::string& la = cfg_.hu_listen_addr;
        if (!la.empty() && la != "0.0.0.0") {
            in_addr ia{};
            if (::inet_pton(AF_INET, la.c_str(), &ia) == 1) {
                setsockopt(listen_fd_, IPPROTO_IP, IP_FREEBIND, &one, sizeof one);
                sockaddr_in b = a; b.sin_addr = ia;
                if (::bind(listen_fd_, (sockaddr*)&b, sizeof b) == 0) { bound = true; where = la; }
                else {
                    std::cerr << "[HeadUnit] cannot bind " << la << ":" << kPort << " (" << strerror(errno) << "); listening on every interface instead" << std::endl;
                    ::close(listen_fd_); listen_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0); setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
                }
            } else std::cerr << "[HeadUnit] hu_listen_addr '" << la << "' is not an IPv4 address; listening on every interface" << std::endl;
        }
        if ((!bound && ::bind(listen_fd_, (sockaddr*)&a, sizeof a) < 0) || ::listen(listen_fd_, 2) < 0) {
            std::cerr << "[HeadUnit] cannot listen on :" << kPort << ": " << strerror(errno) << std::endl; return;
        }
        running_ = true;
        thread_ = std::thread([this] { acceptLoop(); });
        std::cout << "[HeadUnit] Listening on TCP " << where << ":" << kPort << " (phone-facing HU role)" << std::endl;
    }
    void stop() {
        running_ = false;
        { std::lock_guard<std::mutex> lk(m_); if (cur_) cur_->stop(); }
        if (listen_fd_ >= 0) { ::shutdown(listen_fd_, SHUT_RDWR); ::close(listen_fd_); listen_fd_ = -1; }
        if (thread_.joinable()) thread_.join();
    }
    void touchFrame(const TouchFrame& f) { std::lock_guard<std::mutex> lk(m_); if (cur_) cur_->sendTouchFrame(f); }
    void touch(int x, int y, int a) { std::lock_guard<std::mutex> lk(m_); if (cur_) cur_->sendTouch(x, y, a); }
    void setPresence(PresenceCallback cb) { presence_ = std::move(cb); }
    void setNav(std::shared_ptr<NavRelay> r) { nav_ = std::move(r); }
    void setMedia(std::shared_ptr<RawRelay> r) { media_ = std::move(r); }
    void setAv(std::shared_ptr<AvRelay> r) { av_ = std::move(r); }
    void sendUi(int l, int r, int t, int b) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); s = cur_; } if (s) s->requestUiConfig(l, r, t, b); }
    void setUiReply(std::function<void()> f) { std::lock_guard<std::mutex> lk(m_); ui_reply_ = std::move(f); }
    void key(int kc, bool down, bool lp) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); s = cur_; } if (s) s->sendKey(kc, down, lp); }
    void setSensorCaps(const std::vector<int>& f, const std::vector<int>& e) { std::lock_guard<std::mutex> lk(m_); veh_fuel_ = f; veh_ev_ = e; }
    void setSensorTypes(const std::vector<int>& t) { std::lock_guard<std::mutex> lk(m_); veh_sensors_ = t; }
    void setGpsSource(int s) { std::lock_guard<std::mutex> lk(m_); cfg_.gps_source = s ? 1 : 0; std::cout << "[HeadUnit] GPS source: " << (s ? "phone" : "vehicle") << " (next phone session)" << std::endl; }
    void relaySensors(const std::string& raw) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); s = cur_; } if (s) s->relayVehicleSensors(raw); }
    int motion_ = 0, gear_ = 0;
    void setGear(int g) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); gear_ = g; s = cur_; }
#ifdef AA_BRIDGE_DEBUG_SENSORS
        if (s) s->setGearOverride(g);
#endif
    }
    void setMotion(int m) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); motion_ = m; s = cur_; }
#ifdef AA_BRIDGE_DEBUG_SENSORS
        if (s) s->setMotionOverride(m);
#endif
    }
    void setSensors(int d, bool n) { std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); drv_ = d; night_ = n; s = cur_; } if (s) s->setPhoneSensors(d, n); }
    void setVp(const VideoParams& v) { std::lock_guard<std::mutex> lk(m_); vp_ = v; }
    void setWindow(int x, int y, int w, int h) { std::lock_guard<std::mutex> lk(m_); wx_ = x; wy_ = y; ww_ = w; wh_ = h; }

private:
    static constexpr int kPort = 5277;
    static constexpr long kQuietMs = 3000;    // a session that received nothing for this long may be replaced from any address (freeze-then-reconnect)
    static constexpr long kHoldMs = 3500;     // a connection from another address waits up to this long for the live session to go quiet or end
    // Decide whether a new connection from `peer` may replace the live session `old`. Same address: at once. Otherwise wait (bounded) until the old
    // session has been quiet for kQuietMs or has ended; a session that keeps receiving (a live phone sends video / pings) is kept and the newcomer refused.
    bool mayReplace(const std::shared_ptr<HuSession>& old, const std::string& peer, std::string& why) {
        std::string cur_ip; { std::lock_guard<std::mutex> lk(m_); cur_ip = cur_ip_; }
        if (peer != "?" && peer == cur_ip) { why = "same address as the current phone"; return true; }
        const auto t0 = std::chrono::steady_clock::now();
        long quiet = 0;
        for (;;) {
            { std::lock_guard<std::mutex> lk(m_); if (cur_ != old) { why = "the previous session has ended"; return true; } }
            quiet = old->msSinceLastRx();
            if (quiet >= kQuietMs) { why = "the current session (" + cur_ip + ") has received nothing for " + std::to_string(quiet) + " ms"; return true; }
            const long waited = (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            if (waited >= kHoldMs || !running_) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        why = "a live phone session from " + cur_ip + " is active (last message " + std::to_string(quiet) + " ms ago); only the same address, or a session silent for "
            + std::to_string(kQuietMs / 1000) + "+ s, can replace it";
        return false;
    }
    void acceptLoop() {
        while (running_) {
            pollfd p{listen_fd_, POLLIN, 0};
            if (::poll(&p, 1, 500) <= 0) continue;
            int fd = ::accept(listen_fd_, nullptr, nullptr);
            if (fd < 0) continue;
            int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            std::string peer = "?";
            { sockaddr_in pa{}; socklen_t pl = sizeof pa; char ip[32] = "?"; if (getpeername(fd, (sockaddr*)&pa, &pl) == 0) inet_ntop(AF_INET, &pa.sin_addr, ip, sizeof ip);
              peer = ip; std::cout << "[HeadUnit] phone connected (fd " << fd << ", from " << ip << ")" << std::endl; }
            // One phone at a time. A new connection replaces the live session only when it is the same phone (same address) or the live session has gone
            // quiet (nothing received for kQuietMs: the phone froze and is reconnecting, possibly from a new address); otherwise it is refused, so another
            // client on the access point cannot kick the phone off.
            std::shared_ptr<HuSession> old;
            { std::lock_guard<std::mutex> lk(m_); old = cur_; }
            if (old) {
                std::string why;
                if (!mayReplace(old, peer, why)) {
                    std::cout << "[HeadUnit] REJECTED connection from " << peer << ": " << why << std::endl;
                    ::close(fd);
                    continue;
                }
                std::cout << "[HeadUnit] new connection from " << peer << " replaces the current session: " << why << std::endl;
                old->stop();
            }
            if (worker_.joinable()) worker_.join();
            auto s = std::make_shared<HuSession>(cfg_, fd);
            { std::lock_guard<std::mutex> lk(m_); s->onUiConfigReply = ui_reply_; s->setVehicleSensorTypes(veh_sensors_);
#ifdef AA_BRIDGE_DEBUG_SENSORS
                if (motion_) s->setMotionOverride(motion_);
                if (gear_) s->setGearOverride(gear_);
#endif
                s->setVehicleSensorCaps(veh_fuel_, veh_ev_); s->setVideoParams(vp_); if (ww_ > 0) s->setVisibleWindow(wx_, wy_, ww_, wh_); s->setPhoneSensors(drv_, night_); }
            s->setFrameSink([this](const uint8_t* d, size_t n, uint64_t pts) { comp_->pushPhoneFrame(d, n, pts); });
            s->setQueueDepth([this] { return comp_->phoneQueueBytes(); }, 100000);
            if (nav_) {
                std::weak_ptr<HuSession> ws = s; auto r = nav_;
                s->onNavMessage = [r](uint16_t id, const std::string& b) { r->fromPhone(id, b); };
                s->onNavOpen = [r]() { r->phoneChannelOpen(); };
                s->onNavFocus = [r](const std::string& b) { r->focusFromPhone(b); };
                r->setPhoneSend([ws](uint16_t id, const std::string& b) { if (auto x = ws.lock()) x->sendNav(id, b); });
            }
            if (media_) {
                std::weak_ptr<HuSession> ws = s; auto r = media_;
                s->onMediaMessage = [r](uint16_t id, const std::string& b) { r->fromPhone(id, b); };
                s->onMediaOpen = [r]() { r->phoneChannelOpen(); };
                r->setPhoneSend([ws](uint16_t id, const std::string& b) { if (auto x = ws.lock()) x->sendMedia(id, b); });
            }
            if (av_) {
                std::weak_ptr<HuSession> ws = s; auto r = av_;
                s->onAudioStart = [r](int st, int se) { r->phoneAudioStart(st, se); };
                s->onAudioStop = [r](int st) { r->phoneAudioStop(st); };
                s->onAudioData = [r](int st, uint64_t ts, const uint8_t* p, size_t n) { r->phoneAudioData(st, ts, p, n); };
                s->onMicRequest = [r](bool o) { r->phoneMicRequest(o); };
                s->onControlRaw = [r](uint16_t id, const std::string& b) { r->controlFromPhone(id, b); };
                r->setPhone([ws](uint64_t ts, const uint8_t* p, size_t n) { if (auto x = ws.lock()) x->sendMic(ts, p, n); },
                            [ws](uint16_t id, const std::string& b) { if (auto x = ws.lock()) x->sendControl(id, b); });
            }
            { std::lock_guard<std::mutex> lk(m_); cur_ = s; cur_ip_ = peer; }
            worker_ = std::thread([this, s, fd] {
                if (presence_) presence_(true);
                s->run();
                if (nav_) nav_->setPhoneSend({});
                if (media_) media_->setPhoneSend({});
                if (av_) { av_->phoneGone(); av_->clearPhone(); }   // the vehicle keeps its streams/mic/focus for the grace period: a phone that reconnects gets them back silently (see AvRelay.h: the raw teardown + re-setup hung Sync 4)
                { std::lock_guard<std::mutex> lk(m_); if (cur_ == s) cur_.reset(); }
                if (presence_) presence_(false);
                ::close(fd);
                std::cout << "[HeadUnit] phone session finished" << std::endl;
            });
        }
        std::shared_ptr<HuSession> s; { std::lock_guard<std::mutex> lk(m_); s = cur_; }
        if (s) s->stop();
        if (worker_.joinable()) worker_.join();
    }

    Config cfg_;
    std::shared_ptr<Compositor> comp_;
    int listen_fd_ = -1;
    std::atomic<bool> running_{false};
    std::thread thread_, worker_;
    std::mutex m_;
    std::shared_ptr<HuSession> cur_;
    std::string cur_ip_;                                   // the current session's peer address (valid while cur_ is set)
    PresenceCallback presence_;
    std::shared_ptr<NavRelay> nav_; std::shared_ptr<RawRelay> media_;
    std::shared_ptr<AvRelay> av_;
    std::vector<int> veh_sensors_, veh_fuel_, veh_ev_;
    std::function<void()> ui_reply_;
    VideoParams vp_;
    int wx_ = 0, wy_ = 0, ww_ = 0, wh_ = 0;
    int drv_ = 0; bool night_ = false;                     // sensor values for the phone (default: parked, daytime)
};

HeadUnit::HeadUnit(const Config& c, std::shared_ptr<Compositor> comp) : impl_(std::make_unique<Impl>(c, std::move(comp))) {}
HeadUnit::~HeadUnit() { stop(); }
void HeadUnit::start() { impl_->start(); }
void HeadUnit::stop() { impl_->stop(); }
void HeadUnit::setPresenceCallback(PresenceCallback cb) { impl_->setPresence(std::move(cb)); }
void HeadUnit::sendUiConfig(int l, int r, int t, int b) { impl_->sendUi(l, r, t, b); }
void HeadUnit::setUiConfigReplyCallback(std::function<void()> f) { impl_->setUiReply(std::move(f)); }
void HeadUnit::setVehicleSensorCaps(const std::vector<int>& f, const std::vector<int>& e) { impl_->setSensorCaps(f, e); }
void HeadUnit::setVehicleSensorTypes(const std::vector<int>& t) { impl_->setSensorTypes(t); }
void HeadUnit::relayVehicleSensors(const std::string& raw) { impl_->relaySensors(raw); }
void HeadUnit::setAvRelay(std::shared_ptr<AvRelay> r) { impl_->setAv(std::move(r)); }
void HeadUnit::setNavRelay(std::shared_ptr<NavRelay> r) { impl_->setNav(std::move(r)); }
void HeadUnit::setMediaRelay(std::shared_ptr<RawRelay> r) { impl_->setMedia(std::move(r)); }
void HeadUnit::setVisibleWindow(int x, int y, int w, int h) { impl_->setWindow(x, y, w, h); }
void HeadUnit::setVideoParams(const VideoParams& v) { impl_->setVp(v); }
void HeadUnit::setPhoneSensors(int d, bool n) { impl_->setSensors(d, n); }
void HeadUnit::setGpsSource(int s) { impl_->setGpsSource(s); }
void HeadUnit::setMotionOverride(int m) { impl_->setMotion(m); }
void HeadUnit::setGearOverride(int g) { impl_->setGear(g); }
void HeadUnit::injectTouchFrame(const TouchFrame& f) { impl_->touchFrame(f); }
void HeadUnit::injectKey(int keycode, bool down, bool longpress) { impl_->key(keycode, down, longpress); }
void HeadUnit::injectTouch(int x, int y, int a) { impl_->touch(x, y, a); }
