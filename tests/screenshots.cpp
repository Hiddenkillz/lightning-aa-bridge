// Documentation screenshots of the on-screen UI, rendered on the host by the real Menu code (no vehicle, no phone, no camera: panes show their
// placeholder art). Always a RELEASE configuration: refuses to build with AA_BRIDGE_DEBUG_SENSORS. Model data is synthetic and non-personal.
// Built and converted to PNG by tools/gen-screenshots.sh:
//   g++ -std=c++17 -O1 -pthread -Isrc -Isrc/ui tests/screenshots.cpp src/ui/Menu.cpp src/ui/Gfx.cpp src/ui/FontData.cpp src/ui/IconData.cpp \
//       src/ui/Placeholder.cpp src/ui/PlaceholderData.cpp -o /tmp/screenshots && /tmp/screenshots 1042 1080 <outdir>
#ifdef AA_BRIDGE_DEBUG_SENSORS
#error "screenshots are published: build them without AA_BRIDGE_DEBUG_SENSORS (a release configuration)"
#endif
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../src/ui/Menu.h"
using namespace ui;

static int W = 1042, H = 1080;
static std::string out = ".";

static void save(const std::string& name, const Canvas& c) {   // composite over black (every shot below is fully opaque anyway) and write a PPM
    std::vector<uint8_t> px((size_t)W * H * 3);
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        const double a = c.data()[i * 4 + 3] / 255.0;
        for (int k = 0; k < 3; ++k) px[i * 3 + k] = (uint8_t)(c.data()[i * 4 + k] * a);
    }
    const std::string path = out + "/" + name + "-" + std::to_string(W) + "x" + std::to_string(H) + ".ppm";
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); std::exit(1); }
    std::fprintf(f, "P6\n%d %d\n255\n", W, H); std::fwrite(px.data(), 1, px.size(), f); std::fclose(f);
    std::printf("%s\n", path.c_str());
}
static Model mk(Mode mode, const Prefs& p = Prefs()) {   // nothing live: Android Auto and the camera show their placeholder art
    Model m; m.mode = mode; m.prefs = p; m.phone = false; m.camera = false;
    m.layout = compute(mode, p, W, H, 640, 480, false, false);
    m.cam_view = compute(Mode::FullCam, Prefs(), W, H, 640, 480, false, true).camera.rect;
    m.build = "buildroot-20250101"; m.software_line = "buildroot-20250101, slot A";
    m.energy_shown = true;
    return m;
}
static Model::EnergyRow row(const char* l, const char* v, const char* u, int lv = 0) { Model::EnergyRow r; r.label = l; r.value = v; r.unit = u; r.level = lv; return r; }

int main(int argc, char** argv) {
    if (argc > 2) { W = std::atoi(argv[1]); H = std::atoi(argv[2]); }
    if (argc > 3) out = argv[3];
    const bool tall = H >= 1000;            // the vehicle's 1042x1080 window gets every page; 1280x720 a few key ones
    Canvas c(W, H);
    const int64_t t = 100000;

    {   // the control bar over Android Auto (placeholder art: no phone connected)
        Menu m(W, H); Model a = mk(Mode::FullAA); m.noteActivity(t); m.render(c, a, t); save("android-auto-bar", c); }
    if (tall) {   // Split: Android Auto above, camera below (control bar asleep: it only shows for a few seconds after a touch). At 720p the
                  // half-height panes crop the placeholder art, so only the tall window gets this one.
        Menu m(W, H); Prefs p; p.split_ratio = 0.5; Model s = mk(Mode::Split, p); m.render(c, s, t); save("split", c); }
    {   // Window (picture-in-picture camera, bottom-right) with its buttons and the control bar
        Menu m(W, H); Prefs p; p.pip_px = 1.0; p.pip_py = 1.0; Model w = mk(Mode::Pip, p); m.noteActivity(t); m.render(c, w, t); save("window-pip", c); }
    {   // full-screen camera with its control bar
        Menu m(W, H); Model f = mk(Mode::FullCam); m.render(c, f, t); save("camera-full", c); }
    Model st = mk(Mode::Pip);
    st.prefs.start_mode = Mode::Pip; st.prefs.pip_corner = Corner::BR; st.prefs.pip_size = PipSize::M; st.prefs.split_ratio = 0.5;
    {   Menu m(W, H); m.openSettings(); m.render(c, st, t); save("settings", c);
        Model l = st; l.light = true; l.prefs.theme = 2; m.render(c, l, t); save("settings-light", c); }
    {   // Debug (release build: night mode only, no simulated vehicle values)
        Model d = st;
        d.status = "Phone connected  |  Camera OK";
        d.vehicle_kv = {{"Gear", "P"}, {"Parking brake", "On"}, {"Speed", "0 km/h"}, {"Driving status", "0"}, {"Night", "No"}, {"Sent to phone", "0 / day"},
                        {"Camera", "1280x720"}, {"CPU", "47 \xc2\xb0" "C"}, {"Phone", "Session up"}};
        d.update_line = "Up to date"; d.update_hint = "Running buildroot-20250101, slot A. Nothing restarts by itself.";
        Menu m(W, H); m.setScreen(Screen::Debug); m.render(c, d, t); save("debug", c);
        if (tall) {   // two-tap confirm: the first tap arms Restart bridge in place (solid red, countdown line along the bottom)
            m.activate(ID_DBG_RESTART, d); m.render(c, d, t + 1000); save("debug-confirm", c); }
    }
    if (tall) {
        {   Model e = st; Menu m(W, H); m.setScreen(Screen::Experimental); m.render(c, e, t); save("experimental", c); }
        {   Model cn = st; cn.bt_phone_radio = "AA-Bridge"; cn.bt_vehicle_radio = "Bridge Phone";
            cn.bt_vehicle_paired = 1; cn.bt_vehicle_name = "Ford F-150 Lightning"; cn.bt_vehicle_connected = true;
            Model::BtDevice a; a.name = "Galaxy S24"; a.addr = "AA:BB:CC:00:11:22"; a.connected = true;
            Model::BtDevice b; b.name = "Pixel 9a"; b.addr = "AA:BB:CC:33:44:55";
            cn.bt_phones = {a, b};
            Menu m(W, H); m.setScreen(Screen::Connections); m.render(c, cn, t); save("connections", c); }
        {   // Energy page: driving and charging (OBD-II data; synthetic values)
            const char* F = "\xc2\xb0" "F";
            Model ed = mk(Mode::Energy); ed.moving = true;
            ed.energy_big_a_label = "Power"; ed.energy_big_a = "+18.6 kW"; ed.energy_big_b_label = "mi/kWh (30 s)"; ed.energy_big_b = "2.5";
            ed.energy_rows = {row("Battery", "64.0", "%"), row("Energy remaining", "70.0", "kWh"), row("Pack temperature", "77", F), row("Preconditioning", "off", ""),
                row("Thermal mode", "Off", ""), row("12 V battery", "12.50", "V"), row("12 V current", "+1", "A"), row("12 V charge", "80", "%"), row("Battery health", "98.0", "%"),
                row("Pack min / max", "75 / 79", F), row("Coolant inlet", "72", F), row("Heater", "Cabin  1.5 kW", "", 1), row("Pack voltage", "360", "V"), row("Pack current", "-50", "A"),
                row("Capacity", "200.0", "Ah"), row("Lifetime throughput", "5000", "Ah"), row("Module spread", "0.40", "%"), row("Module V min / avg", "3.80 / 3.82", "V"),
                row("Motor / inverter", "110 / 100", F), row("12 V age", "300", "days"), row("Outside / cabin", "60 / 70", F), row("Odometer", "10000", "mi"),
                row("Speed source", "vehicle link", "", -1)};
            ed.energy_link = "OBD: 2000 replies, 0 errors";
            { Menu m(W, H); m.render(c, ed, t); save("energy-driving", c); }
            Model ec = ed; ec.moving = false;
            ec.energy_big_a_label = "Charging"; ec.energy_big_a = "9.6 kW"; ec.energy_big_b_label = "Battery / target"; ec.energy_big_b = "64% to 90%";
            ec.energy_rows = {row("Charge state", "Charging", "", 1), row("Charger offers", "40 A", ""), row("Drawing", "40 A @ 240 V", ""), row("Into the pack", "26.0 A @ 360 V", ""),
                row("Pack allows", "9.6", "kW"), row("Charger max", "9.6", "kW"), row("Pack asks for", "27 A / 365 V", ""), row("Coupler temp", "70", F), row("Energy remaining", "70.0", "kWh"),
                row("Pack temperature", "75", F), row("Pack min / max", "73 / 77", F), row("Thermal mode", "Off", ""), row("Coolant inlet", "70", F), row("12 V battery", "13.60 V  +12 A", ""),
                row("Battery health", "98.0", "%"), row("Outside / cabin", "60 / 70", F)};
            ec.energy_link = "OBD: charging view, 1500 replies";
            { Menu m(W, H); m.render(c, ec, t); save("energy-charging", c); }
        }
    }
    return 0;
}
