// Call-control logic: HfClient (toward the phone), AgServer (toward the vehicle) and CallCore joining them, driven by a scripted fake phone and a fake vehicle.
// Also the SCO audio pump over socketpairs.
#include "../src/btcall/Hfp.h"
#include "../src/btcall/Pump.h"
#include <sys/socket.h>
#include <algorithm>
#include <iostream>
#include <cstring>
static int fails = 0;
#define CHK(c, m) do { if (!(c)) { std::cout << "FAIL: " << m << std::endl; ++fails; } else std::cout << "ok:   " << m << std::endl; } while (0)
using namespace hfp;
static bool has(const std::string& hay, const std::string& n) { return hay.find(n) != std::string::npos; }

// A phone (Audio Gateway) that answers the way an Android phone does.
struct FakePhone {
    std::string rx, out; HfClient* hf = nullptr; std::vector<std::string> got;
    void onBytes(const std::string& s) {
        for (auto& l : takeLines(rx, s.data(), s.size())) {
            got.push_back(l); std::string r;
            if (startsWith(l.c_str(), "AT+BRSF")) r = "\r\n+BRSF: 4063\r\n\r\nOK\r\n";
            else if (l == "AT+CIND=?") r = "\r\n+CIND: (\"service\",(0,1)),(\"call\",(0,1)),(\"call_setup\",(0,3)),(\"callheld\",(0,2)),(\"signal\",(0,5)),(\"roam\",(0,1)),(\"battchg\",(0,5))\r\n\r\nOK\r\n";
            else if (l == "AT+CIND?") r = "\r\n+CIND: 1,0,0,0,4,0,5\r\n\r\nOK\r\n";
            else if (l == "AT+COPS?") r = "\r\n+COPS: 0,0,\"T-Mobile\"\r\n\r\nOK\r\n";
            else if (l == "AT+CHLD=?") r = "\r\nERROR\r\n";
            else r = "\r\nOK\r\n";
            if (hf) hf->feed(r.data(), r.size());
        }
    }
    void unsolicited(const std::string& s) { if (hf) hf->feed(s.data(), s.size()); }
};
struct FakeVehicle {                       // a head unit (Hands-Free) talking to AgServer
    std::string all, rx; AgServer* ag = nullptr;
    void onBytes(const std::string& s) { all += s; }
    void say(const std::string& l) { std::string s = l + "\r"; if (ag) ag->feed(s.data(), s.size()); }
    void clear() { all.clear(); }
};

// one end-to-end wideband-speech (bt_hfp_wbs) scenario through CallCore: the phone always offers mSBC (+BCS:2); the vehicle's AT+BRSF always
// claims codec negotiation; vehListsMsbc controls whether its AT+BAC includes codec 2. Checks what each leg's SCO should finally use.
static void wbsScenario(const char* label, int mode, bool phoneWbs, bool vehWbs, bool vehListsMsbc, int expectPhone, int expectVeh) {
    CallCore core; FakePhone ph; FakeVehicle veh; ph.hf = &core.phone; veh.ag = &core.vehicle;
    core.phone.send = [&](const std::string& s) { ph.onBytes(s); };
    core.vehicle.send = [&](const std::string& s) { veh.onBytes(s); };
    core.configureWbs(mode, phoneWbs, vehWbs);
    core.phone.start();
    veh.say("AT+BRSF=1015");                                     // already includes bit 7 (0x80): the vehicle claims codec negotiation too
    veh.say("AT+CIND=?"); veh.say("AT+CIND?"); veh.say("AT+CMER=3,0,0,1");
    veh.clear();
    veh.say(vehListsMsbc ? "AT+BAC=1,2" : "AT+BAC=1");
    ph.unsolicited("\r\n+BCS: 2\r\n"); ph.unsolicited("\r\nOK\r\n");    // the phone (AG) offers mSBC before opening its call audio
    bool pending = core.vehicle.beginAudioOpen(core.wantVehicleMsbc(), 1000);   // the bridge opens the vehicle leg's audio
    if (pending) {
        size_t p = veh.all.rfind("+BCS: ");
        int offered = p == std::string::npos ? 1 : toInt(veh.all.substr(p + 6, 1));
        veh.say("AT+BCS=" + std::to_string(offered));            // the vehicle agrees with whatever the AG offered
    }
    CHK(core.phone.selectedCodec() == expectPhone, std::string(label) + ": phone leg settles on codec " + std::to_string(expectPhone));
    CHK(core.vehicle.selectedCodec() == expectVeh, std::string(label) + ": vehicle leg settles on codec " + std::to_string(expectVeh));
}

int main() {
    CallCore core; FakePhone ph; FakeVehicle veh; ph.hf = &core.phone; veh.ag = &core.vehicle;
    core.phone.send = [&](const std::string& s) { ph.onBytes(s); };
    core.vehicle.send = [&](const std::string& s) { veh.onBytes(s); };
    int audio_events = 0; bool audio_now = false;
    core.onCallAudio = [&](bool a) { ++audio_events; audio_now = a; };

    // ---- phone side handshake
    core.phone.start();
    CHK(core.phone.ready(), "phone service level connection comes up");
    CHK(core.vehicle.ind.service == 1 && core.vehicle.ind.signal == 4 && core.vehicle.ind.battchg == 5, "phone indicators (service/signal/battery) land in the vehicle-facing state");
    CHK(core.vehicle.operatorName == "T-Mobile", "operator name taken from the phone");
    bool sentCmer = false, sentBrsf = false; for (auto& g : ph.got) { if (g == "AT+CMER=3,0,0,1") sentCmer = true; if (g == "AT+BRSF=36") sentBrsf = true; }
    CHK(sentCmer && sentBrsf, "HF advertises features 36 (CLI + enhanced call status; no codec negotiation) and enables indicator events");

    // ---- vehicle side handshake (what a Ford HF does)
    veh.say("AT+BRSF=1015"); CHK(has(veh.all, "+BRSF: 96") && has(veh.all, "OK"), "AG answers BRSF without codec negotiation (96)");
    veh.clear(); veh.say("AT+CIND=?"); CHK(has(veh.all, "\"callsetup\",(0,3)") && has(veh.all, "\"battchg\",(0,5)"), "AG lists its 7 indicators");
    veh.clear(); veh.say("AT+CIND?"); CHK(has(veh.all, "+CIND: 1,0,0,0,4,0,5"), "AG reports the phone's current state");
    bool vready = false; core.vehicle.onReady = [&] { vready = true; };
    veh.clear(); veh.say("AT+CMER=3,0,0,1"); CHK(vready && core.vehicle.ready(), "AT+CMER completes the vehicle's service level connection");
    veh.clear(); veh.say("AT+CHLD=?"); CHK(has(veh.all, "ERROR"), "no 3-way calling claimed");
    veh.clear(); veh.say("AT+CLIP=1"); veh.say("AT+CCWA=1"); veh.say("AT+VGS=8"); veh.say("AT+NREC=0"); CHK(!has(veh.all, "ERROR"), "CLIP / CCWA / VGS / NREC accepted");
    veh.clear(); veh.say("AT+XAPL=iPhone,2"); CHK(has(veh.all, "ERROR"), "unknown vendor commands are refused cleanly");
    veh.clear(); veh.say("AT+COPS?"); CHK(has(veh.all, "+COPS: 0,0,\"T-Mobile\""), "operator query answered");

    // ---- incoming call
    veh.clear();
    ph.unsolicited("\r\n+CIEV: 3,1\r\n"); ph.unsolicited("\r\nRING\r\n"); ph.unsolicited("\r\n+CLIP: \"+18005550123\",145\r\n");
    CHK(has(veh.all, "+CIEV: 3,1"), "callsetup=1 forwarded to the vehicle immediately");
    CHK(core.vehicle.number == "+18005550123" && core.vehicle.numberType == 145, "caller id captured");
    core.tick(1000); CHK(has(veh.all, "RING") && has(veh.all, "+CLIP: \"+18005550123\",145"), "ring generated for the vehicle with caller id");
    size_t n1 = veh.all.size(); core.tick(1500); CHK(veh.all.size() == n1, "no second ring after 0.5 s");
    core.tick(3600); CHK(veh.all.size() > n1, "ring repeats after 2.5 s");
    CHK(!audio_now, "no call audio while it is only ringing");
    veh.clear(); veh.say("AT+CLCC"); CHK(has(veh.all, "+CLCC: 1,1,4,0,0,\"+18005550123\",145"), "AT+CLCC shows the incoming call");

    // ---- vehicle answers
    ph.got.clear(); veh.clear(); veh.say("ATA");
    CHK(!ph.got.empty() && ph.got.back() == "ATA" && has(veh.all, "OK"), "ATA from the vehicle becomes ATA to the phone");
    ph.unsolicited("\r\n+CIEV: 3,0\r\n"); ph.unsolicited("\r\n+CIEV: 2,1\r\n");
    CHK(audio_now && core.audioWanted(), "answered call asks for call audio");
    veh.clear(); core.tick(9000); CHK(!has(veh.all, "RING"), "ringing stops once answered");
    veh.clear(); veh.say("AT+CLCC"); CHK(has(veh.all, "+CLCC: 1,0,0,0,0"), "AT+CLCC shows the active call");

    // ---- vehicle hangs up
    ph.got.clear(); veh.say("AT+CHUP"); CHK(!ph.got.empty() && ph.got.back() == "AT+CHUP", "AT+CHUP forwarded");
    ph.unsolicited("\r\n+CIEV: 2,0\r\n"); CHK(!audio_now && core.vehicle.number.empty(), "call end drops audio and clears the number");

    // ---- outgoing call from the vehicle
    ph.got.clear(); veh.clear(); veh.say("ATD8005550199;"); CHK(!ph.got.empty() && ph.got.back() == "ATD8005550199;", "dial forwarded with the number");
    ph.unsolicited("\r\n+CIEV: 3,2\r\n"); CHK(audio_now, "dialing asks for call audio (ringback / answer)");
    CHK(std::find(ph.got.begin(), ph.got.end(), "AT+CLCC") == ph.got.end(), "number known from the vehicle's dial: no call-list query needed");
    ph.unsolicited("\r\n+CIEV: 3,0\r\n"); ph.unsolicited("\r\n+CIEV: 2,1\r\n"); ph.unsolicited("\r\n+CIEV: 2,0\r\n"); CHK(!audio_now, "outgoing call ended");
    ph.got.clear(); veh.say("AT+BLDN"); CHK(ph.got.back() == "AT+BLDN", "redial forwarded");
    ph.got.clear(); veh.say("AT+VTS=5"); CHK(ph.got.back() == "AT+VTS=5", "DTMF forwarded");
    ph.got.clear(); veh.say("AT+BVRA=1"); CHK(ph.got.back() == "AT+BVRA=1", "voice assistant request forwarded to the phone");

    // ---- a call dialled ON THE PHONE: no +CLIP comes; the bridge must ask the call list and give the vehicle the number (otherwise 'Unknown caller')
    ph.got.clear(); veh.clear(); ph.unsolicited("\r\n+CIEV: 3,2\r\n");
    CHK(std::find(ph.got.begin(), ph.got.end(), "AT+CLCC") != ph.got.end(), "outgoing call with no number -> the phone is asked for its call list");
    ph.unsolicited("\r\n+CLCC: 1,0,2,0,0,\"8005550123\",129\r\n\r\nOK\r\n");
    veh.clear(); veh.say("AT+CLCC"); CHK(has(veh.all, "+CLCC: 1,0,2,0,0,\"8005550123\",129"), "vehicle's call list now carries the dialled number");
    ph.unsolicited("\r\n+CIEV: 2,1\r\n"); ph.unsolicited("\r\n+CIEV: 3,0\r\n");                                   // Android order: call=1, then callsetup=0
    { int n = 0; for (auto& g : ph.got) if (g == "AT+CLCC") ++n; CHK(n == 1, "asked once per call, not on every state change"); }
    ph.unsolicited("\r\n+CIEV: 2,0\r\n"); CHK(core.vehicle.number.empty(), "number cleared when the call ends");
    ph.got.clear(); ph.unsolicited("\r\n+CIEV: 3,1\r\n"); ph.unsolicited("\r\nRING\r\n\r\n+CLIP: \"8005550142\",129\r\n");
    CHK(core.vehicle.number == "8005550142", "incoming call: number from +CLIP as before");
    ph.unsolicited("\r\n+CIEV: 3,0\r\n"); ph.unsolicited("\r\n+CIEV: 2,1\r\n"); ph.unsolicited("\r\n+CIEV: 2,0\r\n");

    // ---- a phone call that started on the phone itself (outgoing), phone drops, battery
    veh.clear(); ph.unsolicited("\r\n+CIEV: 7,3\r\n"); CHK(has(veh.all, "+CIEV: 7,3"), "battery level change forwarded");
    veh.clear(); core.phoneDown(); CHK(has(veh.all, "+CIEV: 1,0"), "phone link loss marks the service as unavailable");

    // ---- robustness
    { CallCore c2; std::string big(10000, 'x'); c2.vehicle.feed(big.data(), big.size()); c2.vehicle.feed("\r\nAT+CIND?\r", 11); CHK(true, "garbage and split lines do not crash");
      c2.phone.feed("\xff\xfe\r+CIEV: 9,9\r", 16); CHK(true, "unknown indicator index ignored"); }
    { CallCore c3; std::string o; c3.vehicle.send = [&](const std::string& s) { o += s; }; const char* a = "AT+CIN"; const char* b = "D?\rAT+CMER=3,0,0,1\r"; c3.vehicle.feed(a, 6); c3.vehicle.feed(b, strlen(b)); CHK(has(o, "+CIND:") && c3.vehicle.ready(), "a command split across two reads is reassembled"); }

    // ---- audio pump
    { int A[2], B[2]; socketpair(AF_UNIX, SOCK_SEQPACKET, 0, A); socketpair(AF_UNIX, SOCK_SEQPACKET, 0, B);
      std::atomic<bool> stop{false}; btcall::PumpStats st; const char* why = nullptr;
      std::thread t([&] { why = btcall::pumpAudio(A[1], B[1], stop, st); });
      uint8_t pkt[60]; for (int i = 0; i < 60; ++i) pkt[i] = (uint8_t)i;
      for (int i = 0; i < 20; ++i) { ::send(A[0], pkt, 60, 0); ::send(B[0], pkt, 48, 0); }
      uint8_t rb[128]; int gotB = 0, gotA = 0; long bytesB = 0, bytesA = 0;
      for (int i = 0; i < 400 && (gotB < 20 || gotA < 20); ++i) { pollfd p[2] = {{B[0], POLLIN, 0}, {A[0], POLLIN, 0}}; if (::poll(p, 2, 10) > 0) {
          if (p[0].revents & POLLIN) { ssize_t n = ::recv(B[0], rb, sizeof rb, 0); if (n > 0) { ++gotB; bytesB += n; } }
          if (p[1].revents & POLLIN) { ssize_t n = ::recv(A[0], rb, sizeof rb, 0); if (n > 0) { ++gotA; bytesA += n; } } } }
      CHK(gotB == 20 && bytesB == 1200, "audio A -> B: 20 packets, 1200 bytes, unchanged");
      CHK(gotA == 20 && bytesA == 960, "audio B -> A: 20 packets, 960 bytes");
      ::close(A[0]); std::this_thread::sleep_for(std::chrono::milliseconds(300)); t.join();
      CHK(why && std::string(why) == "side A closed", "pump ends when one side closes");
      ::close(A[1]); ::close(B[0]); ::close(B[1]); }
    // ---- re-chunking to the destination's SCO packet size (observed: 60-byte phone packets written to a 64-byte dongle link = silence)
    { // AUTO sizing: each side is written in the packet size it sends us (observed: the USB dongle delivers 48 B and silently drops 64 B packets)
      int A[2], B[2]; CHK(::socketpair(AF_UNIX, SOCK_SEQPACKET, 0, A) == 0 && ::socketpair(AF_UNIX, SOCK_SEQPACKET, 0, B) == 0, "socketpairs");
      std::atomic<bool> stop{false}; btcall::PumpStats st; const char* why = nullptr;
      std::thread t([&] { why = btcall::pumpAudio(A[1], B[1], stop, st, 0, -1, -1); });
      std::vector<uint8_t> p60(60, 1), p48(48, 2);
      for (int i = 0; i < 4; ++i) ::send(A[0], p60.data(), 60, 0);           // phone side sends 60-byte packets
      for (int i = 0; i < 5; ++i) ::send(B[0], p48.data(), 48, 0);           // vehicle side sends 48-byte packets
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      std::vector<int> toB, toA; uint8_t buf[256]; ssize_t n;
      while ((n = ::recv(B[0], buf, sizeof buf, MSG_DONTWAIT)) > 0) toB.push_back((int)n);
      while ((n = ::recv(A[0], buf, sizeof buf, MSG_DONTWAIT)) > 0) toA.push_back((int)n);
      CHK(st.rx_a == 60 && st.rx_b == 48 && st.mtu_a == 60 && st.mtu_b == 48, "auto: learned 60 from the phone side and 48 from the vehicle side");
      CHK(toB.size() == 5 && toB[0] == 48, "240 phone bytes -> 5 x 48-byte packets to the vehicle");
      CHK(toA.size() == 4 && toA[0] == 60, "240 vehicle bytes -> 4 x 60-byte packets to the phone");
      stop = true; t.join();
      { // SECOND session with the SAME stats object (as CallBridge does call after call): sizes must be learned again, not inherited or skipped
        int C[2], D[2]; CHK(::socketpair(AF_UNIX, SOCK_SEQPACKET, 0, C) == 0 && ::socketpair(AF_UNIX, SOCK_SEQPACKET, 0, D) == 0, "socketpairs 2");
        std::atomic<bool> stop2{false}; std::thread t2([&] { btcall::pumpAudio(C[1], D[1], stop2, st, 0, -1, -1); });
        std::vector<uint8_t> p60b(60, 3), p48b(48, 4);
        for (int i = 0; i < 4; ++i) ::send(C[0], p60b.data(), 60, 0);
        for (int i = 0; i < 5; ++i) ::send(D[0], p48b.data(), 48, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        std::vector<int> toD, toC;
        while ((n = ::recv(D[0], buf, sizeof buf, MSG_DONTWAIT)) > 0) toD.push_back((int)n);
        while ((n = ::recv(C[0], buf, sizeof buf, MSG_DONTWAIT)) > 0) toC.push_back((int)n);
        CHK(st.rx_a == 60 && st.rx_b == 48 && st.mtu_a == 60 && st.mtu_b == 48 && toD.size() == 5 && toD[0] == 48 && toC.size() == 4 && toC[0] == 60, "second call with the same stats object: sizes learned again (48 to the vehicle, 60 to the phone)");
        stop2 = true; t2.join(); for (int f : {C[0], C[1], D[0], D[1]}) ::close(f);
      }
      for (int f : {A[0], A[1], B[0], B[1]}) ::close(f);
    }
    { int A[2], B[2]; socketpair(AF_UNIX, SOCK_SEQPACKET, 0, A); socketpair(AF_UNIX, SOCK_SEQPACKET, 0, B);
      std::atomic<bool> stop{false}; btcall::PumpStats st; const char* why = nullptr;
      std::thread t([&] { why = btcall::pumpAudio(A[1], B[1], stop, st, 0, 48, 64); });                   // to A: 48-byte packets, to B: 64-byte packets
      uint8_t pkt[64]; for (int i = 0; i < 64; ++i) pkt[i] = (uint8_t)i;
      for (int i = 0; i < 16; ++i) { ::send(A[0], pkt, 60, 0); ::send(B[0], pkt, 60, 0); }       // 16 x 60 = 960 bytes each way
      std::vector<size_t> sizesB, sizesA; long bytesB = 0, bytesA = 0; uint8_t rb[256];
      for (int i = 0; i < 400 && (bytesB < 960 || bytesA < 960); ++i) { pollfd p[2] = {{B[0], POLLIN, 0}, {A[0], POLLIN, 0}}; if (::poll(p, 2, 10) > 0) {
          if (p[0].revents & POLLIN) { ssize_t n = ::recv(B[0], rb, sizeof rb, 0); if (n > 0) { sizesB.push_back((size_t)n); bytesB += n; } }
          if (p[1].revents & POLLIN) { ssize_t n = ::recv(A[0], rb, sizeof rb, 0); if (n > 0) { sizesA.push_back((size_t)n); bytesA += n; } } } }
      bool allB = true; for (auto s : sizesB) allB &= (s == 64); bool allA = true; for (auto s : sizesA) allA &= (s == 48);
      CHK(sizesB.size() == 15 && allB && bytesB == 960, "A -> B: 16 x 60 bytes arrive as 15 x 64-byte packets (960 bytes, nothing lost)");
      CHK(sizesA.size() == 20 && allA && bytesA == 960, "B -> A: 16 x 60 bytes arrive as 20 x 48-byte packets");
      ::close(A[0]); std::this_thread::sleep_for(std::chrono::milliseconds(300)); stop = true; t.join();
      ::close(A[1]); ::close(B[0]); ::close(B[1]); }
    // ---- wideband speech / HD calling (bt_hfp_wbs) -----------------------------------------------------------------------------------
    // HfClient: BRSF codec bit only when enabled, AT+BAC sent right after
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.start();
      CHK(hf.ready(), "wbs off: handshake still completes");
      bool sawBac = false, sawBit = false; for (auto& g : fp.got) { if (startsWith(g.c_str(), "AT+BAC")) sawBac = true; if (g == "AT+BRSF=36") sawBit = true; }
      CHK(sawBit && !sawBac, "wbs off (mode 0): BRSF=36 unchanged, no AT+BAC at all"); }
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(2); hf.setPhoneAdapterWbs(true); hf.start();
      CHK(hf.ready(), "wbs on: handshake still completes with the codec bit claimed");
      CHK(std::find(fp.got.begin(), fp.got.end(), "AT+BRSF=164") != fp.got.end(), "wbs on (mode 2): BRSF claims codec negotiation (bit 7: 36+128=164)");
      CHK(std::find(fp.got.begin(), fp.got.end(), "AT+BAC=1") != fp.got.end(), "wbs on, vehicle capability not yet known at start: AT+BAC restricted to CVSD only"); }
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(1); hf.setPhoneAdapterWbs(true); hf.start();
      CHK(std::find(fp.got.begin(), fp.got.end(), "AT+BAC=1,2") != fp.got.end(), "wbs probe mode: AT+BAC always offers both 1 and 2 (to learn what the phone does)"); }
    // HfClient: +BCS:2 -> AT+BCS=2 when allowed, AT+BCS=1 in probe mode / when the vehicle cannot
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(2); hf.setPhoneAdapterWbs(true); hf.setVehicleCapability(true); hf.start(); CHK(hf.ready(), "mode 2 handshake completes");
      fp.got.clear(); fp.unsolicited("\r\n+BCS: 2\r\n");
      CHK(!fp.got.empty() && fp.got.back() == "AT+BCS=2", "mode 2, vehicle can take mSBC: phone's +BCS:2 offer is accepted (AT+BCS=2)");
      fp.unsolicited("\r\nOK\r\n"); CHK(hf.selectedCodec() == 2, "codec settled at 2 (mSBC) for the phone leg"); }
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(1); hf.setPhoneAdapterWbs(true); hf.setVehicleCapability(true); hf.start();
      fp.got.clear(); fp.unsolicited("\r\n+BCS: 2\r\n");
      CHK(!fp.got.empty() && fp.got.back() == "AT+BCS=1", "probe mode: always answers AT+BCS=1 even though the vehicle could take mSBC (audio stays CVSD)"); }
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(2); hf.setPhoneAdapterWbs(true); hf.setVehicleCapability(false); hf.start();
      fp.got.clear(); fp.unsolicited("\r\n+BCS: 2\r\n");
      CHK(!fp.got.empty() && fp.got.back() == "AT+BCS=1", "mode 2 but the vehicle cannot take mSBC right now: phone's codec 2 offer is declined (AT+BCS=1)"); }
    // HfClient: AT+BAC resend when the vehicle capability changes
    { HfClient hf; FakePhone fp; fp.hf = &hf; hf.send = [&](const std::string& s) { fp.onBytes(s); };
      hf.setWbsMode(2); hf.setPhoneAdapterWbs(true); hf.start(); CHK(hf.ready(), "mode 2 ready for resend test");
      fp.got.clear(); hf.setVehicleCapability(true);
      CHK(!fp.got.empty() && fp.got.back() == "AT+BAC=1,2", "vehicle capability became available: AT+BAC re-sent offering mSBC");
      fp.got.clear(); hf.setVehicleCapability(false);
      CHK(!fp.got.empty() && fp.got.back() == "AT+BAC=1", "vehicle capability lost: AT+BAC re-sent restricted to CVSD");
      fp.got.clear(); hf.setVehicleCapability(false);
      CHK(fp.got.empty(), "no change in vehicle capability: AT+BAC is not resent redundantly"); }
    // AgServer: BRSF bit only when enabled
    { AgServer ag; std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=1015\r", 13); CHK(has(out, "+BRSF: 96"), "wbs off: AG's BRSF unchanged (96)"); }
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true); std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=1015\r", 13); CHK(has(out, "+BRSF: 608"), "wbs on: AG claims codec negotiation too (bit 9: 96+512=608)"); }
    // AgServer: AT+BAC parsing
    { AgServer ag; std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BAC=1,2\r", 11); CHK(has(out, "OK") && ag.hfCodecs().size() == 2 && ag.hfCodecs()[0] == 1 && ag.hfCodecs()[1] == 2, "AT+BAC=1,2 parsed and OK'd");
      out.clear(); ag.feed("AT+BAC=1\r", 9); CHK(has(out, "OK") && ag.hfCodecs().size() == 1 && ag.hfCodecs()[0] == 1, "AT+BAC=1 parsed and OK'd");
      out.clear(); ag.feed("AT+BAC=x,y\r", 11); CHK(has(out, "ERROR"), "AT+BAC with garbage is refused with ERROR"); }
    // AgServer: audio-open flow emits +BCS:2 and waits for AT+BCS=2
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true); std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=1015\r", 13); ag.feed("AT+BAC=1,2\r", 11); out.clear();     // 1015 already claims codec negotiation (bit 7 set)
      int cbCodec = -1; bool cbTimeout = false, cbCalled = false; ag.onAudioCodecSelected = [&](int c, bool t) { cbCodec = c; cbTimeout = t; cbCalled = true; };
      bool pending = ag.beginAudioOpen(true, 1000);
      CHK(pending && has(out, "+BCS: 2"), "opening audio with mSBC wanted, both sides claiming codec negotiation: offers +BCS:2");
      out.clear(); ag.feed("AT+BCS=2\r", 9);
      CHK(cbCalled && cbCodec == 2 && !cbTimeout && has(out, "OK"), "vehicle agrees: codec settled at 2 (mSBC)"); }
    // AgServer: AT+BCS with wrong id -> ERROR + CVSD
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true); std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=1015\r", 13); ag.feed("AT+BAC=1,2\r", 11);
      int cbCodec = -1; bool cbTimeout = false; ag.onAudioCodecSelected = [&](int c, bool t) { cbCodec = c; cbTimeout = t; };
      ag.beginAudioOpen(true, 1000); out.clear(); ag.feed("AT+BCS=9\r", 9);
      CHK(has(out, "ERROR") && cbCodec == 1 && !cbTimeout, "vehicle answers AT+BCS with an unsupported id: ERROR and fall back to CVSD"); }
    // AgServer: timeout -> CVSD
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true);
      ag.feed("AT+BRSF=1015\r", 13); ag.feed("AT+BAC=1,2\r", 11);
      int cbCodec = -1; bool cbTimeout = false; ag.onAudioCodecSelected = [&](int c, bool t) { cbCodec = c; cbTimeout = t; };
      ag.beginAudioOpen(true, 1000, 2000);
      ag.tick(2999); CHK(cbCodec == -1, "not yet timed out with 1999 ms elapsed");
      ag.tick(3001); CHK(cbCodec == 1 && cbTimeout, "no AT+BCS reply within the timeout: falls back to CVSD"); }
    // AgServer: AT+BAC arriving after +BCS restarts selection
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true); std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=1015\r", 13); ag.feed("AT+BAC=1\r", 9);
      int cbCodec = -1; ag.onAudioCodecSelected = [&](int c, bool) { cbCodec = c; };
      bool pending = ag.beginAudioOpen(true, 1000);
      CHK(pending && has(out, "+BCS: 1"), "vehicle only listed CVSD so far: offers +BCS:1");
      out.clear(); ag.feed("AT+BAC=1,2\r", 11);
      CHK(has(out, "+BCS: 2"), "AT+BAC changed while codec selection was pending: restarts with +BCS:2");
      out.clear(); ag.feed("AT+BCS=2\r", 9); CHK(cbCodec == 2, "restarted selection settles on mSBC"); }
    // AgServer: no codec negotiation claimed by the HF -> no +BCS at all
    { AgServer ag; ag.setWbsMode(2); ag.setAdapterWbs(true); std::string out; ag.send = [&](const std::string& s) { out += s; };
      ag.feed("AT+BRSF=887\r", 12); out.clear();                                   // 887 = 1015 with bit 7 (codec negotiation) cleared
      bool pending = ag.beginAudioOpen(true, 1000);
      CHK(!pending && ag.selectedCodec() == 1 && out.find("+BCS") == std::string::npos, "HF did not claim codec negotiation: audio opens CVSD directly, no +BCS exchange"); }
    // CallCore: end-to-end codec decision matrix
    wbsScenario("mode 0 (off)",                      0, false, false, false, 1, 1);
    wbsScenario("mode 1 (probe), both adapters wbs", 1, true,  true,  true,  1, 1);
    wbsScenario("mode 2, both adapters wbs, vehicle lists mSBC", 2, true, true, true, 2, 2);
    wbsScenario("mode 2, vehicle adapter cannot do wbs",         2, true, false, true, 1, 1);
    wbsScenario("mode 2, vehicle adapter ok but never lists mSBC", 2, true, true, false, 1, 1);

    std::cout << (fails ? "HFP TEST FAILED" : "HFP ALL PASSED") << std::endl; return fails ? 1 : 0;
}
