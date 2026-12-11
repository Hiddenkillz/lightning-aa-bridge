// AvRelay: audio + control-channel hub between the two AA sessions (phone <-> vehicle).
//   audio  : phone -> vehicle PCM for MEDIA and GUIDANCE (start/stop/data), vehicle microphone -> phone (open request / PCM)
//   control: raw control-channel messages that are not ours to answer: phone->vehicle {18 AudioFocusRequest, 23 BatteryStatus, 24 CallAvailability},
//            vehicle->phone {17 VoiceSessionNotification, 19 AudioFocusNotification}
// Nothing here parses audio: PCM is carried as it arrives (both sides are configured to the same format; the vehicle's own advertised format decides it).
// Senders are always called OUTSIDE the lock. Counters are logged by the owner.
//
// STATE RECONCILIATION: the relay keeps two pictures: what the PHONE wants (wish_*) and what the VEHICLE has been told (veh_*).
// Only differences are sent to the vehicle. Why: every Sync 4 grey screen in the logs (8 of 8) followed the same second: the phone's Wi-Fi link
// to the Pi stalled, the phone dropped its AA session and reconnected, and the Pi relayed the raw teardown + re-setup into Sync's live session:
// audio STOP, microphone CLOSE, focus RELEASE, focus GAIN 50 ms later. A real phone never does that, and Sync's AA stack hangs on it (USB stays
// configured, Sync never pings again, only a Sync reboot recovers). So now:
//   - phoneGone(): the vehicle keeps its audio streams, microphone and focus; a reconcile runs after grace_ms (default 45 s). A phone that returns
//     in time and asks for what the vehicle already has gets nothing sent to the vehicle at all.
//   - START/STOP/mic that would repeat the vehicle's current state are suppressed.
//   - focus RELEASE is held focus_hold_ms (default 1.5 s): a GAIN inside the window cancels both (net state unchanged). Focus requests to the
//     vehicle are never sent closer than focus_gap_ms apart (default 1 s).
//   - reconcile sends the remaining differences one message at a time, step_ms (default 500) apart.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class AvRelay {
public:
    enum Stream { MEDIA = 0, GUIDANCE = 1, kStreams = 2 };
    using Raw = std::function<void(uint16_t id, const std::string& body)>;
    using Start = std::function<void(int stream, int session)>;
    using Stop = std::function<void(int stream)>;
    using Data = std::function<void(int stream, uint64_t ts_us, const uint8_t* pcm, size_t n)>;
    using MicOpen = std::function<void(bool open)>;
    using MicData = std::function<void(uint64_t ts_us, const uint8_t* pcm, size_t n)>;

    static bool phoneToTruckControl(uint16_t id) { return id == 18 || id == 23 || id == 24; }
    static bool truckToPhoneControl(uint16_t id) { return id == 17 || id == 19; }

    AvRelay() { worker_ = std::thread([this] { workerLoop(); }); }
    ~AvRelay() { { std::lock_guard<std::mutex> l(m_); quit_ = true; } cv_.notify_all(); if (worker_.joinable()) worker_.join(); }
    AvRelay(const AvRelay&) = delete; AvRelay& operator=(const AvRelay&) = delete;

    // timing knobs (ms); tests shorten them
    void setTiming(int grace_ms, int focus_hold_ms, int focus_gap_ms, int step_ms) { std::lock_guard<std::mutex> l(m_); grace_ms_ = grace_ms; focus_hold_ms_ = focus_hold_ms; focus_gap_ms_ = focus_gap_ms; step_ms_ = step_ms; }

    // ---- vehicle side registrations (set when the vehicle session is up, {} when it is gone)
    // A new vehicle session (e.g. after a USB re-attach) is told what the phone wants right now: active audio streams, an open microphone and the
    // phone's audio focus request (observed: without the focus replay Sync acked every chunk of a whole drive and played none).
    void setTruck(Start s, Stop e, Data d, MicOpen m, Raw ctl) {
        bool act[kStreams]; int sess[kStreams]; bool mic; Start fs; MicOpen fm; Raw fc; std::string focus;
        { std::lock_guard<std::mutex> l(m_); t_start_ = std::move(s); t_stop_ = std::move(e); t_data_ = std::move(d); t_mic_ = std::move(m); t_ctl_ = std::move(ctl);
          for (int i = 0; i < kStreams; ++i) { act[i] = wish_active_[i]; sess[i] = session_[i]; veh_active_[i] = act[i]; } mic = wish_mic_ || call_mic_; veh_mic_ = mic;
          fs = t_start_; fm = t_mic_; fc = t_ctl_; focus = wish_focus_; veh_focus_ = focus; release_due_ms_ = 0; deferred_focus_.clear(); reconcile_due_ms_ = 0; last_focus_sent_ms_ = 0; for (auto& p : pending_start_) p = false; }
        for (int i = 0; i < kStreams; ++i) if (act[i] && fs) { log("replaying active audio stream " + std::to_string(i) + " to the new vehicle session"); fs(i, sess[i]); }
        if (mic && fm) { log("replaying open microphone to the new vehicle session"); fm(true); }
        if (fc && !focus.empty()) { log("replaying the phone's audio focus request (" + focusName(focus) + ") to the new vehicle session"); fc(18, focus); { std::lock_guard<std::mutex> l(m_); last_focus_sent_ms_ = nowMs(); } } }
    void clearTruck() { std::lock_guard<std::mutex> l(m_); t_start_ = nullptr; t_stop_ = nullptr; t_data_ = nullptr; t_mic_ = nullptr; t_ctl_ = nullptr;
        for (int i = 0; i < kStreams; ++i) veh_active_[i] = false; veh_mic_ = false; veh_focus_.clear(); release_due_ms_ = 0; deferred_focus_.clear(); reconcile_due_ms_ = 0; for (auto& p : pending_start_) p = false; }
    // ---- phone side registrations
    void setPhone(MicData mic, Raw ctl) { std::lock_guard<std::mutex> l(m_); p_mic_ = std::move(mic); p_ctl_ = std::move(ctl); }
    void clearPhone() { std::lock_guard<std::mutex> l(m_); p_mic_ = nullptr; p_ctl_ = nullptr; }
    // The phone's session ended (link lost or closed). The vehicle is told NOTHING now: its streams, microphone and focus stay as they are until the
    // reconcile after the grace period, by which time the phone is usually back and wanting the same things.
    void phoneGone() {
        int grace; { std::lock_guard<std::mutex> l(m_); for (int i = 0; i < kStreams; ++i) wish_active_[i] = false; wish_mic_ = false; wish_focus_.clear(); release_due_ms_ = 0; deferred_focus_.clear(); for (auto& p : pending_start_) p = false;
          grace = grace_ms_; reconcile_due_ms_ = nowMs() + grace_ms_; ++phone_gone_; }
        log("phone gone: the vehicle keeps its audio streams, microphone and focus for " + std::to_string(grace / 1000) + " s (reconcile then)"); cv_.notify_all(); }

    // ---- phone -> vehicle
    void phoneAudioStart(int s, int session) {
        // ORDER RULE: the vehicle must hold the phone's focus BEFORE a stream starts. A START that reaches Sync ahead of a deferred/held GAIN leaves
        // a started stream it never plays (observed: silence after every lag-guard restart until Sync was rebooted). So any pending focus
        // request goes out first, right now, pacing or not.
        // The focus PACING still holds (a RELEASE and a GAIN close together are what hung Sync): if the gap since the last focus request has not
        // passed, the START waits with the GAIN, and the worker sends GAIN then START together once it has.
        Start f; Raw fc; std::string focus_first; bool dup = false, held = false;
        { std::lock_guard<std::mutex> l(m_); f = t_start_; fc = t_ctl_;
          if (s >= 0 && s < kStreams) { wish_active_[s] = true; session_[s] = session; }
          if (f && fc && !wish_focus_.empty() && (veh_focus_ != wish_focus_ || !deferred_focus_.empty())) {
              const int64_t now = nowMs();
              if (now - last_focus_sent_ms_ >= focus_gap_ms_) { focus_first = wish_focus_; veh_focus_ = wish_focus_; deferred_focus_.clear(); release_due_ms_ = 0; last_focus_sent_ms_ = now; }
              else if (s >= 0 && s < kStreams) { deferred_focus_ = wish_focus_; release_due_ms_ = 0; pending_start_[s] = true; held = true; }
          }
          if (!held && s >= 0 && s < kStreams) { dup = veh_active_[s]; if (f) veh_active_[s] = true; } }
        if (held) { log("phone audio START stream " + std::to_string(s) + " held: it follows the focus request when the focus pacing allows"); cv_.notify_all(); return; }
        if (!focus_first.empty()) { log("control phone->vehicle id=18 (" + focusName(focus_first) + ", flushed ahead of the audio START)"); fc(18, focus_first); }
        if (dup) { log("phone audio START stream " + std::to_string(s) + ": the vehicle already has it (suppressed)"); return; }
        log("phone audio START stream " + std::to_string(s) + (f ? "" : " (no vehicle session: dropped)")); if (f) f(s, session); }
    void phoneAudioStop(int s) {
        Stop f; bool had = false; { std::lock_guard<std::mutex> l(m_); f = t_stop_; if (s >= 0 && s < kStreams) { wish_active_[s] = false; had = veh_active_[s]; veh_active_[s] = false;
            if (pending_start_[s]) { pending_start_[s] = false; log_q_ = "phone audio STOP stream " + std::to_string(s) + ": its START was still held (nothing sent)"; } } }
        if (!log_q_.empty()) { std::string q; std::swap(q, log_q_); log(q); return; }
        if (f && !had) { log("phone audio STOP stream " + std::to_string(s) + ": the vehicle has no such stream (suppressed)"); return; }
        log("phone audio STOP stream " + std::to_string(s)); if (f) f(s); }
    void phoneAudioData(int s, uint64_t ts, const uint8_t* p, size_t n) {
        Data f; { std::lock_guard<std::mutex> l(m_); f = t_data_; if (s >= 0 && s < kStreams) { bytes_in_[s] += n; if (!f) ++no_truck_[s]; } }
        if (f) f(s, ts, p, n); }
    void phoneMicRequest(bool open) {
        MicOpen f; bool want, same; { std::lock_guard<std::mutex> l(m_); f = t_mic_; wish_mic_ = open; want = open || call_mic_; same = (want == veh_mic_); if (f) veh_mic_ = want; }
        if (f && same) { log(std::string("phone microphone ") + (open ? "OPEN" : "CLOSE") + ": the vehicle is already there (suppressed)"); return; }
        log(std::string("phone microphone ") + (open ? "OPEN" : "CLOSE") + (f ? "" : " (no vehicle session: dropped)")); if (f) f(want); }
    // a phone call carried over this link (bt_call_aa): the call bridge needs the vehicle microphone too; while it does, the microphone goes to the call, not to the phone
    void setCallMic(bool open, MicData tap) {
        MicOpen f; bool want, same; { std::lock_guard<std::mutex> l(m_); call_mic_ = open; call_tap_ = open ? std::move(tap) : MicData(); f = t_mic_; want = open || wish_mic_; same = (want == veh_mic_); if (f) veh_mic_ = want; }
        if (f && same) { log(std::string("call microphone ") + (open ? "OPEN" : "CLOSE") + ": the vehicle is already there (suppressed)"); return; }
        log(std::string("call microphone ") + (open ? "OPEN" : "CLOSE") + (f ? "" : " (no vehicle session: dropped)")); if (f) f(want); }
    // AudioFocusRequest body: field 1 varint = audio_focus_type (1 GAIN, 2 GAIN_TRANSIENT, 3 GAIN_TRANSIENT_MAY_DUCK, 4 RELEASE)
    static int focusType(const std::string& b) { if (b.size() >= 2 && (uint8_t)b[0] == 0x08) return (uint8_t)b[1] & 0x7f; return -1; }
    static std::string focusName(const std::string& b) { const int t = focusType(b); return t == 1 ? "GAIN" : t == 2 ? "GAIN_TRANSIENT" : t == 3 ? "GAIN_TRANSIENT_MAY_DUCK" : t == 4 ? "RELEASE" : "type " + std::to_string(t); }
    std::string focusRequest() const { std::lock_guard<std::mutex> l(m_); return wish_focus_; }       // the phone's current wish (empty = none / released)
    std::string vehicleFocus() const { std::lock_guard<std::mutex> l(m_); return veh_focus_; }        // what the vehicle has been asked for
    void controlFromPhone(uint16_t id, const std::string& b) {
        if (id == 18) { focusFromPhone(b); return; }
        Raw f; { std::lock_guard<std::mutex> l(m_); f = t_ctl_; ++ctl_to_truck_; }
        if (!phoneToTruckControl(id)) return;
        log("control phone->vehicle id=" + std::to_string(id) + " len=" + std::to_string(b.size()) + (f ? "" : " (no vehicle session: dropped)")); if (f) f(id, b); }
    // ---- vehicle -> phone
    void micDataFromTruck(uint64_t ts, const uint8_t* p, size_t n) { MicData f, tap; { std::lock_guard<std::mutex> l(m_); f = p_mic_; tap = call_tap_; mic_bytes_ += n; } if (tap) tap(ts, p, n); else if (f) f(ts, p, n); }
    void controlFromTruck(uint16_t id, const std::string& b) {
        Raw f; { std::lock_guard<std::mutex> l(m_); f = p_ctl_; ++ctl_to_phone_; } if (!truckToPhoneControl(id)) return;
        log("control vehicle->phone id=" + std::to_string(id) + " len=" + std::to_string(b.size()) + (f ? "" : " (no phone session: dropped)")); if (f) f(id, b); }

    long bytesIn(int s) const { std::lock_guard<std::mutex> l(m_); return bytes_in_[s]; }
    long micBytes() const { std::lock_guard<std::mutex> l(m_); return mic_bytes_; }
    long phoneGoneCount() const { std::lock_guard<std::mutex> l(m_); return phone_gone_; }
    long suppressedToVehicle() const { std::lock_guard<std::mutex> l(m_); return suppressed_; }
private:
    static int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void log(const std::string& s) { std::lock_guard<std::mutex> l(lm_); if (++logged_ <= 600) std::cout << "[Av] " << s << std::endl; }
    // focus from the phone: RELEASE is held; a gain inside the hold window cancels both; a gain equal to what the vehicle holds is suppressed; otherwise paced.
    void focusFromPhone(const std::string& b) {
        const int t = focusType(b); Raw f; std::string send, msg;
        { std::lock_guard<std::mutex> l(m_); ++ctl_to_truck_; f = t_ctl_;
          if (t == 4) { wish_focus_.clear(); deferred_focus_.clear();
              if (!f) return;
              if (veh_focus_.empty()) { ++suppressed_; msg = "focus RELEASE: the vehicle holds no focus for us (suppressed)"; }
              else { release_due_ms_ = nowMs() + focus_hold_ms_; msg = "focus RELEASE held " + std::to_string(focus_hold_ms_) + " ms (a GAIN inside the window cancels both)"; }
          } else { wish_focus_ = b;
              if (!f) { msg = "focus " + focusName(b) + " remembered (no vehicle session)"; }
              else if (release_due_ms_ && veh_focus_ == b) { release_due_ms_ = 0; ++suppressed_; deferred_focus_.clear(); msg = "focus " + focusName(b) + " right after a RELEASE: both cancelled, the vehicle keeps " + focusName(veh_focus_); }
              else if (veh_focus_ == b) { ++suppressed_; deferred_focus_.clear(); msg = "focus " + focusName(b) + ": the vehicle already holds it (suppressed)"; }
              else { release_due_ms_ = 0; const int64_t now = nowMs();
                  if (now - last_focus_sent_ms_ < focus_gap_ms_) { deferred_focus_ = b; msg = "focus " + focusName(b) + " deferred (last request to the vehicle " + std::to_string(now - last_focus_sent_ms_) + " ms ago)"; }
                  else { send = b; veh_focus_ = b; last_focus_sent_ms_ = now; } } } }
        if (!msg.empty()) log(msg);
        if (!send.empty()) { log("control phone->vehicle id=18 (" + focusName(send) + ")"); f(18, send); }
        cv_.notify_all(); }
    // timer thread: held RELEASE, deferred focus, reconcile after the grace period
    void workerLoop() {
        std::unique_lock<std::mutex> l(m_);
        while (!quit_) {
            const int64_t now = nowMs();
            int64_t next = now + 1000;
            if (release_due_ms_) next = std::min(next, release_due_ms_);
            if (!deferred_focus_.empty()) next = std::min(next, last_focus_sent_ms_ + focus_gap_ms_);
            if (reconcile_due_ms_) next = std::min(next, reconcile_due_ms_);
            if (next > now) { cv_.wait_for(l, std::chrono::milliseconds(next - now)); continue; }
            Raw fc = t_ctl_; Stop fs = t_stop_; MicOpen fm = t_mic_;
            if (release_due_ms_ && now >= release_due_ms_) { release_due_ms_ = 0;
                if (fc && !veh_focus_.empty()) { veh_focus_.clear(); last_focus_sent_ms_ = now; l.unlock(); log("control phone->vehicle id=18 (RELEASE, held window passed)"); fc(18, std::string("\x08\x04", 2)); l.lock(); }
                continue; }
            if (!deferred_focus_.empty() && now - last_focus_sent_ms_ >= focus_gap_ms_) { std::string b = deferred_focus_; deferred_focus_.clear();
                if (fc && veh_focus_ != b) { veh_focus_ = b; last_focus_sent_ms_ = now; l.unlock(); log("control phone->vehicle id=18 (" + focusName(b) + ", deferred)"); fc(18, b); l.lock(); }
                for (int i = 0; i < kStreams; ++i) if (pending_start_[i]) { pending_start_[i] = false;   // held STARTs go right behind their focus request
                    Start st = t_start_; const int se = session_[i]; if (!st || !wish_active_[i] || veh_active_[i]) continue; veh_active_[i] = true;
                    l.unlock(); log("phone audio START stream " + std::to_string(i) + " (held for the focus request)"); st(i, se); l.lock(); }
                continue; }
            if (reconcile_due_ms_ && now >= reconcile_due_ms_) {   // one difference per pass, step_ms_ apart
                bool done = true;
                for (int i = 0; i < kStreams && done; ++i) if (veh_active_[i] && !wish_active_[i]) { done = false; veh_active_[i] = false; reconcile_due_ms_ = now + step_ms_;
                    if (fs) { l.unlock(); log("reconcile: the phone no longer streams " + std::to_string(i) + " -> audio STOP to the vehicle"); fs(i); l.lock(); } }
                if (done) { const bool want = wish_mic_ || call_mic_; if (veh_mic_ != want) { done = false; veh_mic_ = want; reconcile_due_ms_ = now + step_ms_;
                    if (fm) { l.unlock(); log(std::string("reconcile: microphone ") + (want ? "OPEN" : "CLOSE") + " to the vehicle"); fm(want); l.lock(); } } }
                if (done) { if (!veh_focus_.empty() && wish_focus_.empty()) { done = false; veh_focus_.clear(); last_focus_sent_ms_ = now; reconcile_due_ms_ = now + step_ms_;
                    if (fc) { l.unlock(); log("reconcile: the phone holds no focus -> RELEASE to the vehicle"); fc(18, std::string("\x08\x04", 2)); l.lock(); } }
                    else if (!wish_focus_.empty() && veh_focus_ != wish_focus_) { done = false; veh_focus_ = wish_focus_; last_focus_sent_ms_ = now; reconcile_due_ms_ = now + step_ms_; std::string b = veh_focus_;
                    if (fc) { l.unlock(); log("reconcile: focus " + focusName(b) + " to the vehicle"); fc(18, b); l.lock(); } } }
                if (done) { reconcile_due_ms_ = 0; l.unlock(); log("reconcile: the vehicle matches the phone (nothing to send)"); l.lock(); }
                continue; }
        }
    }
    mutable std::mutex m_, lm_; std::condition_variable cv_; std::thread worker_; bool quit_ = false;
    int grace_ms_ = 45000, focus_hold_ms_ = 1500, focus_gap_ms_ = 1000, step_ms_ = 500;
    int64_t release_due_ms_ = 0, reconcile_due_ms_ = 0, last_focus_sent_ms_ = 0; std::string deferred_focus_;
    std::string wish_focus_, veh_focus_;                                         // phone's current focus wish / what the vehicle has been asked for
    Start t_start_; Stop t_stop_; Data t_data_; MicOpen t_mic_; Raw t_ctl_; MicData p_mic_; Raw p_ctl_; MicData call_tap_; bool call_mic_ = false;
    bool wish_active_[kStreams] = {false, false}, veh_active_[kStreams] = {false, false}, pending_start_[kStreams] = {false, false}; std::string log_q_; int session_[kStreams] = {0, 0}; bool wish_mic_ = false, veh_mic_ = false;
    long bytes_in_[kStreams] = {0, 0}, no_truck_[kStreams] = {0, 0}, mic_bytes_ = 0, ctl_to_truck_ = 0, ctl_to_phone_ = 0, logged_ = 0, phone_gone_ = 0, suppressed_ = 0;
};
