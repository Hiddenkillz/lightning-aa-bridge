// g++ -std=c++17 -pthread -Isrc tests/avrelay_test.cpp -o avrelay_test && ./avrelay_test
#include "AvRelay.h"
#include <vector>
#include <algorithm>
#include <chrono>
#include <thread>
static int fails = 0;
#define CHK(c, m) do { if (!(c)) { ++fails; std::cout << "FAIL: " << m << std::endl; } else std::cout << "ok: " << m << std::endl; } while (0)
int main() {
    AvRelay r; int starts = 0, stops = 0, last_stream = -1; std::string pcm; bool micOpen = false; std::vector<std::pair<uint16_t, std::string>> toTruck, toPhone; std::string micGot;
    r.phoneAudioData(0, 1, (const uint8_t*)"x", 1); CHK(r.bytesIn(0) == 1, "audio with no vehicle session is counted and dropped without crashing");
    r.setTruck([&](int s, int) { ++starts; last_stream = s; }, [&](int) { ++stops; }, [&](int, uint64_t, const uint8_t* p, size_t n) { pcm.append((const char*)p, n); }, [&](bool o) { micOpen = o; },
               [&](uint16_t id, const std::string& b) { toTruck.push_back({id, b}); });
    r.setPhone([&](uint64_t, const uint8_t* p, size_t n) { micGot.append((const char*)p, n); }, [&](uint16_t id, const std::string& b) { toPhone.push_back({id, b}); });
    r.phoneAudioStart(1, 7); CHK(starts == 1 && last_stream == 1, "start reaches the vehicle with its stream");
    r.phoneAudioData(1, 5, (const uint8_t*)"abcd", 4); r.phoneAudioData(1, 6, (const uint8_t*)"efgh", 4); CHK(pcm == "abcdefgh", "PCM is carried unchanged and in order");
    r.phoneAudioStop(1); CHK(stops == 1, "stop reaches the vehicle");
    r.phoneMicRequest(true); CHK(micOpen, "mic open request reaches the vehicle"); r.phoneMicRequest(false); CHK(!micOpen, "mic close request reaches the vehicle");
    r.micDataFromTruck(9, (const uint8_t*)"mic1", 4); r.micDataFromTruck(10, (const uint8_t*)"mic2", 4); CHK(micGot == "mic1mic2" && r.micBytes() == 8, "microphone PCM flows vehicle -> phone");
    r.controlFromPhone(18, "F"); r.controlFromPhone(23, "B"); r.controlFromPhone(24, "C"); r.controlFromPhone(7, "no"); CHK(toTruck.size() == 3 && toTruck[0].first == 18 && toTruck[1].first == 23 && toTruck[2].first == 24, "focus request / battery / call availability go to the vehicle, nothing else");
    r.controlFromTruck(17, "V"); r.controlFromTruck(19, "N"); r.controlFromTruck(11, "ping"); CHK(toPhone.size() == 2 && toPhone[0].first == 17 && toPhone[1].first == 19, "voice + audio-focus notifications go to the phone, nothing else");
    // a NEW vehicle session while the phone is streaming MEDIA (stream 0 stopped earlier, 1 stopped) and the mic is closed: nothing to replay
    { int rs = 0; AvRelay q; q.phoneAudioStart(1, 42); q.phoneMicRequest(true); int gs = -1, gsess = -1; bool gm = false;
      q.setTruck([&](int s, int se) { ++rs; gs = s; gsess = se; }, [](int) {}, [](int, uint64_t, const uint8_t*, size_t) {}, [&](bool o) { gm = o; }, [](uint16_t, const std::string&) {});
      CHK(rs == 1 && gs == 1 && gsess == 42 && gm, "a new vehicle session is told about the stream the phone is already playing, and the open microphone"); }
    r.clearTruck(); r.phoneAudioStart(0, 1); r.controlFromPhone(23, "B"); CHK(starts == 1 && toTruck.size() == 3, "vehicle session gone: nothing forwarded, no crash");
    r.clearPhone(); r.micDataFromTruck(1, (const uint8_t*)"z", 1); r.controlFromTruck(17, "V"); CHK(toPhone.size() == 2, "phone session gone: nothing forwarded, no crash");
    {   // audio focus request survives a vehicle session change
        AvRelay q; std::vector<std::pair<uint16_t, std::string>> tt;
        q.controlFromPhone(18, std::string("\x08\x01", 2));                                        // GAIN with no vehicle session: remembered
        CHK(q.focusRequest() == std::string("\x08\x01", 2), "focus GAIN with no vehicle session is remembered");
        q.setTruck([](int, int) {}, [](int) {}, [](int, uint64_t, const uint8_t*, size_t) {}, [](bool) {}, [&](uint16_t id, const std::string& b) { tt.push_back({id, b}); });
        CHK(tt.size() == 1 && tt[0].first == 18 && tt[0].second == std::string("\x08\x01", 2), "...and sent to the vehicle session that appears");
        q.clearTruck(); tt.clear();
        q.setTruck([](int, int) {}, [](int) {}, [](int, uint64_t, const uint8_t*, size_t) {}, [](bool) {}, [&](uint16_t id, const std::string& b) { tt.push_back({id, b}); });
        CHK(tt.size() == 1 && tt[0].first == 18, "replayed again to the next vehicle session (USB re-attach)");
        q.controlFromPhone(18, std::string("\x08\x04", 2)); tt.clear(); q.clearTruck();                 // RELEASE: forgotten
        q.setTruck([](int, int) {}, [](int) {}, [](int, uint64_t, const uint8_t*, size_t) {}, [](bool) {}, [&](uint16_t id, const std::string& b) { tt.push_back({id, b}); });
        CHK(tt.empty() && q.focusRequest().empty(), "after RELEASE nothing is replayed");
    }
    {   // STATE RECONCILIATION: the exact sequence that hung Sync 4 (phone link stalls, phone session drops and reconnects within seconds)
        AvRelay q; q.setTiming(400, 150, 100, 50);                       // grace 0.4 s, release hold 150 ms, focus gap 100 ms, step 50 ms
        std::vector<std::string> veh;                                     // everything sent to the vehicle, in order
        q.setTruck([&](int s, int) { veh.push_back("START" + std::to_string(s)); }, [&](int s) { veh.push_back("STOP" + std::to_string(s)); }, [](int, uint64_t, const uint8_t*, size_t) {},
                   [&](bool o) { veh.push_back(o ? "MIC_OPEN" : "MIC_CLOSE"); }, [&](uint16_t id, const std::string& b) { veh.push_back(id == 18 ? "FOCUS_" + AvRelay::focusName(b) : "CTL"); });
        const std::string GAIN("\x08\x01", 2), RELEASE("\x08\x04", 2);
        q.controlFromPhone(18, GAIN); q.phoneAudioStart(0, 1); q.phoneMicRequest(true);
        CHK(veh.size() == 3 && veh[0] == "FOCUS_GAIN" && veh[1] == "START0" && veh[2] == "MIC_OPEN", "live phone: focus, start and mic reach the vehicle"); veh.clear();
        q.phoneGone();                                                    // the HeadUnit's session-end path
        CHK(veh.empty(), "phone gone: NOTHING is sent to the vehicle");
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        q.controlFromPhone(18, RELEASE); q.controlFromPhone(18, GAIN);   // the new session's first act: RELEASE then GAIN 50 ms later (the killer pair)
        q.phoneAudioStart(0, 2); q.phoneMicRequest(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));     // past the grace period: reconcile runs
        CHK(veh.empty(), "phone back wanting the same things: still NOTHING sent to the vehicle (release+gain cancelled, start/mic suppressed)");
        CHK(q.suppressedToVehicle() >= 1 && q.vehicleFocus() == GAIN, "the vehicle still holds GAIN");
        // phone gone for good: after the grace period the vehicle is wound down one step at a time
        q.phoneGone(); std::this_thread::sleep_for(std::chrono::milliseconds(900));
        CHK(veh.size() == 3 && veh[0] == "STOP0" && veh[1] == "MIC_CLOSE" && veh[2] == "FOCUS_RELEASE", "phone gone for good: STOP, mic CLOSE, focus RELEASE, in that order, spaced"); veh.clear();
        // a lone RELEASE from a live phone (user paused): sent after the hold window
        q.controlFromPhone(18, GAIN); std::this_thread::sleep_for(std::chrono::milliseconds(120)); veh.clear();
        q.controlFromPhone(18, RELEASE); CHK(veh.empty(), "RELEASE is held"); std::this_thread::sleep_for(std::chrono::milliseconds(300));
        CHK(veh.size() == 1 && veh[0] == "FOCUS_RELEASE", "...and sent once the window passes with no GAIN");
        // ORDER RULE: a START flushes a deferred GAIN ahead of itself (the observed lag-guard-restart silence)
        q.controlFromPhone(18, GAIN); std::this_thread::sleep_for(std::chrono::milliseconds(120)); veh.clear();
        q.controlFromPhone(18, RELEASE); std::this_thread::sleep_for(std::chrono::milliseconds(200));   // RELEASE sent after the hold
        q.controlFromPhone(18, GAIN);                                                                                 // inside the focus gap: deferred
        CHK(veh.size() == 1 && veh[0] == "FOCUS_RELEASE", "GAIN right after a RELEASE is deferred by the pacing");
        q.phoneAudioStart(0, 9);
        CHK(veh.size() == 1, "an audio START inside the focus gap is HELD too (pacing kept: RELEASE and GAIN never close together)");
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        CHK(veh.size() == 3 && veh[1] == "FOCUS_GAIN" && veh[2] == "START0", "...then GAIN goes out and the START right behind it (focus before stream)");
        std::this_thread::sleep_for(std::chrono::milliseconds(200)); CHK(veh.size() == 3, "nothing is sent twice");
        q.phoneAudioStop(0); veh.clear();
        // repeated START from a live phone is not repeated to the vehicle
        q.phoneAudioStart(1, 5); q.phoneAudioStart(1, 6); CHK(std::count(veh.begin(), veh.end(), "START1") == 1, "a second START for a running stream is suppressed");
        q.phoneAudioStop(1); q.phoneAudioStop(1); CHK(std::count(veh.begin(), veh.end(), "STOP1") == 1, "a second STOP for a stopped stream is suppressed");
    }
    std::cout << (fails ? "AVRELAY TEST FAILED" : "AVRELAY TEST PASSED") << std::endl; return fails ? 1 : 0;
}
