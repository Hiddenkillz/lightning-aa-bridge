// Runs the real BtBootstrap against a fake BlueZ (tests/fake_bluez.py) on a private D-Bus for N seconds, so the shell test can look at its log.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "../src/headunit/BtBootstrap.h"
int main(int argc, char** argv) {
    Config c; c.bt_bootstrap = true; c.ap_password = "testpassword"; c.ap_iface = "lo";
    if (std::getenv("AA_TEST_RELEASE")) c.bt_release_phone = true;
    if (const char* p = std::getenv("AA_TEST_PHONE_PROFILE")) c.bt_phone_profile = p;
    if (const char* k = std::getenv("AA_TEST_HF_KEEP_S")) c.bt_hf_keep_s = atoi(k);
    BtBootstrap bt(c); bt.start();
    if (std::getenv("AA_TEST_PHONE_ACTIVE")) bt.setPhoneActive(true);
    // pairing policy: press "Pair a phone" / Reset Bluetooth / Forget at these times (s)
    const int pairAt = std::getenv("AA_TEST_PAIR_AT") ? atoi(std::getenv("AA_TEST_PAIR_AT")) : -1, resetAt = std::getenv("AA_TEST_RESET_AT") ? atoi(std::getenv("AA_TEST_RESET_AT")) : -1;
    const int forgetAt = std::getenv("AA_TEST_FORGET_AT") ? atoi(std::getenv("AA_TEST_FORGET_AT")) : -1;
    const int total = argc > 1 ? atoi(argv[1]) : 30;
    for (int t = 0; t < total; ++t) {
        if (t == pairAt) { std::printf("[test] Pair a phone\n"); std::fflush(stdout); bt.openPairingWindow(); }
        if (t == resetAt) { std::printf("[test] Reset Bluetooth\n"); std::fflush(stdout); bt.reset(); }
        if (t == forgetAt) { std::printf("[test] Forget 11:22:33:44:55:66\n"); std::fflush(stdout); bt.forget("11:22:33:44:55:66"); }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    bt.stop();
    std::printf("[test] stopped cleanly\n");
    return 0;
}
