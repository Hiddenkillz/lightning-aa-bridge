// Host test for Menu: state machine + rendering.
// g++ -std=c++17 -O1 -pthread -DAA_BRIDGE_DEBUG_SENSORS -Isrc -Isrc/ui tests/menu_test.cpp src/ui/Menu.cpp src/ui/Gfx.cpp src/ui/FontData.cpp src/ui/IconData.cpp \
//     src/ui/Placeholder.cpp src/ui/PlaceholderData.cpp -o /tmp/menu_test && /tmp/menu_test 1042 1080 && /tmp/menu_test 1280 720
// Renders are saved as /tmp/menu-<name>.ppm.
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include "../src/ui/Menu.h"
using namespace ui;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static int W = 1280, H = 720;      // override: menu_test <w> <h>  (the Sync 4 window is 694x720 at 720p, 1042x1080 at 1080p)

static void backdrop(std::vector<uint8_t>& bg) {   // synthetic "Android Auto-ish" backdrop so translucency/legibility can be judged
    bg.assign((size_t)W * H * 3, 0);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        uint8_t* p = &bg[((size_t)y * W + x) * 3];
        p[0] = 30 + x * 40 / W; p[1] = 60 + y * 60 / H; p[2] = 110;
        if (((x / 160) + (y / 120)) % 2 == 0) { p[0] += 18; p[1] += 18; p[2] += 18; }
    }
}
static void save(const char* name, const Canvas& c, std::vector<uint8_t> bg) {
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        double a = c.data()[i * 4 + 3] / 255.0;
        for (int k = 0; k < 3; ++k) bg[i * 3 + k] = (uint8_t)(c.data()[i * 4 + k] * a + bg[i * 3 + k] * (1 - a));
    }
    std::string path = std::string("/tmp/menu-") + name + ".ppm";
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fprintf(f, "P6\n%d %d\n255\n", W, H); std::fwrite(bg.data(), 1, bg.size(), f); std::fclose(f);
}
static int G(int a1080, int a720) { const double k = std::clamp((H - 720) / 360.0, 0.0, 1.0); return a720 + (int)std::lround((a1080 - a720) * k); }   // design token (same as Menu::G)
static const uint8_t* px(const Canvas& c, int x, int y) { return c.data() + ((size_t)y * c.w() + x) * 4; }
static bool near(const uint8_t* p, int r, int g, int b, int tol = 12) { return std::abs(p[0] - r) <= tol && std::abs(p[1] - g) <= tol && std::abs(p[2] - b) <= tol; }
static const UiButton* findBtn(const Menu& m, int id) { for (auto& b : m.buttons()) if (b.id == id) return &b; return nullptr; }
static uint8_t alphaAt(const Canvas& c, int x, int y) { return c.data()[((size_t)y * c.w() + x) * 4 + 3]; }
static Model mk(Mode mode, bool phone, bool cam, const Prefs& p = Prefs()) {
    Model m; m.mode = mode; m.prefs = p; m.phone = phone; m.camera = cam;
    m.layout = compute(mode, p, W, H, 640, 480, phone, cam);
    return m;
}

int main(int argc, char** argv) {
    if (argc > 2) { W = atoi(argv[1]); H = atoi(argv[2]); }
    const double sc = H / 720.0;
    Canvas c(W, H);
    std::vector<uint8_t> bg; backdrop(bg);
    int64_t t = 1000;
    Menu m(W, H);

    // ---- live Android Auto, nobody touched the screen: NOTHING is drawn and nothing is hit-testable (no tab, no pill) ----
    Model aa = mk(Mode::FullAA, true, true);
    m.render(c, aa, t);
    CHECK(m.screen() == Screen::Hidden && !m.needsPanel(aa) && m.buttons().empty());
    CHECK(c.contentBounds().w == 0 || c.contentBounds().h == 0);                    // fully transparent
    save("aa-idle", c, bg);
    CHECK(!m.tick(t + 1000));                                                         // idle stays idle (no redraw churn)

    // ---- any touch anywhere wakes the top-centre control bar (5 tiles, inside the fixed bar region); the touch itself still goes to the phone ----
    CHECK(m.noteActivity(t) == true);                                                 // it woke something that needs drawing
    m.render(c, aa, t);
    CHECK(m.barOpen(aa) && findBtn(m, ID_MODE_AA) && findBtn(m, ID_MODE_CAM) && findBtn(m, ID_MODE_PIP) && findBtn(m, ID_MODE_SPLIT) && findBtn(m, ID_SETTINGS) && m.buttons().size() == 5);
    { Rect hr = handleRect(W, H), br = m.barRect();
      for (auto& b : m.buttons()) CHECK(b.rect.w == kBarTile && b.rect.h == kBarTile && b.rect.x >= hr.x && b.rect.y >= hr.y && b.rect.x + b.rect.w <= hr.x + hr.w && b.rect.y + b.rect.h <= hr.y + hr.h);
      CHECK(br.x >= hr.x && br.x + br.w <= hr.x + hr.w && br.y + br.h <= hr.y + hr.h);                                       // the bar lies inside the cheap layer's region
      CHECK(br.y == 12 && br.h == 66 && br.w == barWidth(5, 1) && std::abs(br.x - (W - br.x - br.w)) <= 1);                     // top 12 px, centred, 5 tiles + 1 separator
      for (auto& b : m.buttons()) CHECK(b.rect.y == br.y + 7);                                                                    // one row: 1 px border + 6 px padding
      const UiButton* sel = findBtn(m, ID_MODE_AA); const UiButton* rest = findBtn(m, ID_MODE_CAM);
      CHECK(near(px(c, sel->rect.x + sel->rect.w / 2, sel->rect.y + 3), 0x2F, 0x80, 0xFF));                                       // selected mode tile: filled blue
      CHECK(near(px(c, rest->rect.x + rest->rect.w / 2, rest->rect.y + 3), 0x14, 0x1A, 0x26) && px(c, rest->rect.x + rest->rect.w / 2, rest->rect.y + 3)[3] < 255); }   // others: bar background
    CHECK(!m.needsPanel(aa));                                                         // still the cheap small layer with live AA
    save("aa-bar", c, bg);
    CHECK(m.noteActivity(t + 500) == false);                                          // already awake: no redraw needed
    // touches outside the pill are NOT absorbed: the router sends them on to the phone
    { InputRouter r; r.configure(W, H, W, H, W, H); r.setButtons(m.buttons()); r.setLayout(aa.layout);
      auto hit = r.route(W / 2, H / 2, Action::Down); CHECK(hit.target == Target::Phone); r.route(W / 2, H / 2, Action::Up);
      Rect pb = findBtn(m, ID_MODE_CAM)->rect; hit = r.route(pb.x + 5, pb.y + 5, Action::Down); CHECK(hit.target == Target::Ui && hit.ui_id == ID_MODE_CAM); r.route(pb.x + 5, pb.y + 5, Action::Up); }
    // it disappears by itself a few seconds after the LAST touch (each touch restarts the timer)
    m.noteActivity(t + 2500);
    CHECK(!m.tick(t + 4500));                                                         // 2 s after the last touch: still there
    CHECK(m.tick(t + 7000));                                                          // 4.5 s after: time to redraw without it
    m.render(c, aa, t + 7000); CHECK(m.buttons().empty() && !m.barOpen(aa));
    // choosing a mode keeps the bar for the usual few seconds, then it goes
    Intent it = m.activate(ID_MODE_SPLIT, aa); CHECK(it.kind == Intent::SetMode && it.i == (int)Mode::Split && m.screen() == Screen::Home);
    m.noteActivity(t + 8000); CHECK(!m.tick(t + 10000)); CHECK(m.tick(t + 13000) && m.screen() == Screen::Hidden);
    // the bar never closes by itself in the full-screen camera; there it is simply always there (same rule as the old pill)
    Model cam = mk(Mode::FullCam, true, true);
    m.hide(); m.render(c, cam, t + 100000);                    // nobody touched for ages
    CHECK(m.screen() == Screen::Hidden && m.barOpen(cam) && findBtn(m, ID_MODE_AA) && !findBtn(m, ID_HANDLE));
    CHECK(!m.tick(t + 160000));
    CHECK(m.needsPanel(cam));
    // no mode is ever greyed out: all five buttons enabled with nothing connected
    { Model none = mk(Mode::FullAA, false, false); m.open(); m.render(c, none, t);
      for (int id : {ID_MODE_AA, ID_MODE_CAM, ID_MODE_PIP, ID_MODE_SPLIT, ID_SETTINGS}) CHECK(m.activate(id, none).kind != Intent::None || id == ID_SETTINGS);
      m.hide(); }

    // ---- placeholders: a wanted pane without a live source shows its art; live panes are left clear ----
    { Model na = mk(Mode::FullAA, false, true); Menu mm(W, H); mm.render(c, na, t);
      CHECK(mm.needsPanel(na) && alphaAt(c, W / 2, H / 2) == 255 && alphaAt(c, 3, 3) == 255);                                         // art covers the whole window
      save("aa-placeholder", c, bg);
      Model la = mk(Mode::FullAA, true, true); mm.render(c, la, t); CHECK(!mm.needsPanel(la) && alphaAt(c, W / 2, H / 2) == 0); }
    { Model nc = mk(Mode::FullCam, true, false); Menu mm(W, H); mm.render(c, nc, t);
      CHECK(alphaAt(c, W / 2, H / 2) == 255);                                                                                         // camera art in the (letterboxed) camera pane
      save("cam-placeholder", c, bg); }
    { Model pc = mk(Mode::Pip, false, true); Menu mm(W, H); mm.render(c, pc, t);                                                      // AA art behind a LIVE camera window
      Rect cr = pc.layout.camera.rect;
      CHECK(alphaAt(c, cr.x + cr.w / 2, cr.y + cr.h / 2) == 0 && alphaAt(c, 20, 20) == 255);                                           // hole where the live camera is
      save("pip-aa-placeholder", c, bg); }
    { Model pn = mk(Mode::Pip, true, false); Menu mm(W, H); mm.render(c, pn, t);                                                      // camera art in the PiP, live phone around it
      Rect cr = pn.layout.camera.rect;
      CHECK(alphaAt(c, cr.x + cr.w / 2, cr.y + cr.h / 2) == 255 && alphaAt(c, 20, 20) == 0 && alphaAt(c, cr.x, cr.y) < 255);        // rounded corner
      save("pip-cam-placeholder", c, bg); }
    { Model sp = mk(Mode::Split, false, false); Menu mm(W, H); mm.render(c, sp, t); save("split-both-placeholders", c, bg);
      Rect pr = sp.layout.phone.rect, cr = sp.layout.camera.rect;
      CHECK(alphaAt(c, pr.x + pr.w / 2, pr.y + pr.h / 2) == 255 && alphaAt(c, cr.x + cr.w / 2, cr.y + cr.h / 2) == 255); }

    // ---- window buttons inside the camera pane: PiP = Max, Close.  Split = PiP, Max, Close. The body takes no taps (router: Camera, ignored) ----
    { Model pip = mk(Mode::Pip, true, true); Menu mm(W, H); mm.render(c, pip, t + 50000); CHECK(!findBtn(mm, ID_PANE_MAX));   // asleep: no buttons
      mm.noteActivity(t); mm.render(c, pip, t); save("pip-live", c, bg);
      Rect cr = pip.layout.camera.rect;
      const UiButton* mx = findBtn(mm, ID_PANE_MAX); const UiButton* cl = findBtn(mm, ID_PANE_CLOSE);
      CHECK(mx && cl && !findBtn(mm, ID_PANE_PIP));
      CHECK(cl->rect.x + cl->rect.w == cr.x + cr.w - 10 && cl->rect.y + cl->rect.h == cr.y + cr.h - 10 && mx->rect.x + mx->rect.w + 8 == cl->rect.x);   // bottom-right, inset 10, 8 apart
      CHECK(mx->rect.w == 52 && mx->rect.h == 52 && cl->rect.w == 52 && cl->rect.h == 52);
      { Prefs bp; bp.pip_py = 1.0; Model pr = mk(Mode::Pip, true, false, bp); pr.precond_shown = true; pr.precond = 1; pr.energy_shown = true;   // as the prototype's "pip" capture
        Menu mp(W, H); mp.noteActivity(t); mp.render(c, pr, t); save("pip", c, bg);                                                              // (camera art stands in for the video)
        const Rect r = pr.layout.camera.rect; CHECK(alphaAt(c, r.x, r.y + r.h - 1) < 255 && alphaAt(c, r.x + r.w / 2, r.y + r.h / 2) == 255);   // rounded corner
        CHECK(near(px(c, findBtn(mp, ID_PRECOND)->rect.x + 26, findBtn(mp, ID_PRECOND)->rect.y + 3), 0xF2, 0xB5, 0x3A)); }                    // Precondition on: amber tile
      CHECK(mm.activate(ID_PANE_MAX, pip).kind == Intent::SetMode && mm.activate(ID_PANE_MAX, pip).i == (int)Mode::FullCam);
      CHECK(mm.activate(ID_PANE_CLOSE, pip).i == (int)Mode::FullAA);                                                                // close -> full-screen Android Auto
      Model sp = mk(Mode::Split, true, true); mm.render(c, sp, t); save("split-live", c, bg);
      CHECK(!findBtn(mm, ID_PANE_PIP) && !findBtn(mm, ID_PANE_MAX) && !findBtn(mm, ID_PANE_CLOSE));                                // split has NO window buttons (by design)
      CHECK(!findBtn(mm, ID_SPLIT_HANDLE));                                                                                        // no grab band unless config split_drag
      { Model en = sp; en.split_drag_enabled = true; mm.render(c, en, t); CHECK(findBtn(mm, ID_SPLIT_HANDLE) && findBtn(mm, ID_SPLIT_HANDLE)->rect.w == W); }
      { Model dr = sp; dr.split_drag_enabled = true; dr.split_dragging = true; dr.split_edge = -1; mm.render(c, dr, t); save("split-dragging-top", c, bg);
        dr.split_edge = 0; dr.layout = compute(Mode::Split, dr.prefs, W, H, 1280, 720, true, true); mm.render(c, dr, t); save("split-dragging", c, bg); }
      { Model tm = sp; tm.mode_changed_ms = t; mm.noteActivity(t); mm.render(c, tm, t + 100); save("mode-toast", c, bg); }
      { // a small PiP dragged to the top centre sits under the control bar: its buttons must never be covered by it
        Prefs bp; bp.pip_frac = 0.30; bp.pip_px = 0.5; bp.pip_py = 0.0; Model top = mk(Mode::Pip, true, true, bp); Menu mb(W, H); mb.noteActivity(t); mb.render(c, top, t); save("pip-top-buttons", c, bg);
        for (int id : {ID_PANE_MAX, ID_PANE_CLOSE}) { Rect b = findBtn(mb, id)->rect; CHECK(!mb.barRect().intersects(b) && b.y + b.h <= H); }
        CHECK(findBtn(mb, ID_MODE_AA)); }                                           // the bar (awake) is there too, and the buttons dodge it
      Model pp = mk(Mode::Pip, false, false); mm.render(c, pp, t); CHECK(findBtn(mm, ID_PANE_MAX) && findBtn(mm, ID_PANE_CLOSE));   // also on a placeholder window
      Model ful = mk(Mode::FullAA, true, true); mm.render(c, ful, t); CHECK(!findBtn(mm, ID_PANE_MAX)); }

    // ---- full-screen camera bar: Fit/Fill, Mirror, Flip | Reset view (zoomed, or a filled picture dragged off centre) ----
    { Prefs p; Model fc = mk(Mode::FullCam, true, true, p); Menu mm(W, H); mm.render(c, fc, t); save("cam-bar", c, bg);
      for (int id : {ID_CAM_FIT, ID_CAM_MIRROR, ID_CAM_FLIP, ID_CAM_RESET}) CHECK(findBtn(mm, id));
      { Rect b = findBtn(mm, ID_CAM_FIT)->rect; CHECK(b.y + b.h <= H && b.h >= 52 && b.x >= 0); }
      {   // four chips, no gap where the removed fifth one was: equal widths, 8 px apart, the group separator before Reset, symmetric side margins
        const Rect f = findBtn(mm, ID_CAM_FIT)->rect, mi = findBtn(mm, ID_CAM_MIRROR)->rect, fl = findBtn(mm, ID_CAM_FLIP)->rect, rs = findBtn(mm, ID_CAM_RESET)->rect;
        CHECK(f.w == mi.w && mi.w == fl.w && fl.w == rs.w && f.y == rs.y);
        CHECK(mi.x - (f.x + f.w) == 8 && fl.x - (mi.x + mi.w) == 8 && rs.x - (fl.x + fl.w) == 8 + G(16, 12));
        CHECK(f.x == G(16, 12) && std::abs((W - (rs.x + rs.w)) - f.x) <= 4);
        int n = 0; for (auto& b : mm.buttons()) if (b.rect.y == f.y && b.rect.h == f.h) ++n; CHECK(n == 4); }
      it = mm.activate(ID_CAM_FIT, fc); CHECK(it.kind == Intent::SetCamFill && it.i == 1);
      it = mm.activate(ID_CAM_MIRROR, fc); CHECK(it.kind == Intent::SetCamMirror && it.i == 1);
      it = mm.activate(ID_CAM_FLIP, fc); CHECK(it.kind == Intent::SetCamFlip && it.i == 1);
      CHECK(mm.activate(ID_CAM_RESET, fc).kind == Intent::None);                                                                   // not zoomed -> disabled
      p.cam_fill = p.cam_mirror = p.cam_flip = true; p.cam_zoom = 2.5; Model on = mk(Mode::FullCam, true, true, p); mm.render(c, on, t); save("cam-bar-on", c, bg);
      CHECK(mm.activate(ID_CAM_FIT, on).i == 0 && mm.activate(ID_CAM_MIRROR, on).i == 0 && mm.activate(ID_CAM_FLIP, on).i == 0);   // toggles go back
      CHECK(mm.activate(ID_CAM_RESET, on).kind == Intent::ResetCamView);
      { Prefs q; q.cam_fill = true; q.cam_pan_y = 0.0; Model pn = mk(Mode::FullCam, true, true, q); mm.render(c, pn, t); save("cam-bar-panned", c, bg);   // Fill, dragged to the top
        CHECK(mm.activate(ID_CAM_RESET, pn).kind == Intent::ResetCamView); }
      { Prefs q; q.cam_fill = true; Model ct = mk(Mode::FullCam, true, true, q); mm.render(c, ct, t); CHECK(mm.activate(ID_CAM_RESET, ct).kind == Intent::None); }   // centred: nothing to reset
      { Prefs q; q.cam_pan_y = 0.0; Model fit = mk(Mode::FullCam, true, true, q); mm.render(c, fit, t); CHECK(mm.activate(ID_CAM_RESET, fit).kind == Intent::None); } }   // Fit shows everything: a stale pan is no reason

    // ---- staged preconditioning toggle: 6 bar tiles inside the bar region; OFF and ON must look clearly different (ON = amber tile); a tap asks for the opposite state ----
    {   Menu pm(W, H); Model pa = mk(Mode::FullAA, true, true); pa.precond_shown = true;
        pm.noteActivity(t); pm.render(c, pa, t);
        CHECK(pm.buttons().size() == 6 && findBtn(pm, ID_PRECOND));
        { Rect hr = handleRect(W, H); for (auto& b : pm.buttons()) CHECK(b.rect.w == kBarTile && b.rect.h == kBarTile && b.rect.x >= hr.x && b.rect.x + b.rect.w <= hr.x + hr.w && b.rect.y + b.rect.h <= hr.y + hr.h);
          CHECK(pm.barRect().w == barWidth(6, 2)); }
        save("bar-precond-off", c, bg);
        Rect pr = findBtn(pm, ID_PRECOND)->rect; const int cx = pr.x + pr.w / 2, cy = pr.y + pr.h - 3;
        std::vector<uint8_t> offPx(c.data() + ((size_t)cy * c.w() + cx) * 4, c.data() + ((size_t)cy * c.w() + cx) * 4 + 4);
        Intent pi = pm.activate(ID_PRECOND, pa); CHECK(pi.kind == Intent::SetPrecond && pi.i == 1);
        pa.precond = 1; pm.render(c, pa, t); save("bar-precond-on", c, bg);
        const uint8_t* onPx = c.data() + ((size_t)cy * c.w() + cx) * 4;
        CHECK(onPx[3] == 255 && onPx[0] > 200 && onPx[2] < 60);                                    // solid orange fill when ON
        CHECK(!(offPx[3] == 255 && offPx[0] > 200 && offPx[2] < 60));                              // not orange when OFF
        pi = pm.activate(ID_PRECOND, pa); CHECK(pi.kind == Intent::SetPrecond && pi.i == 0);
        Model p5 = mk(Mode::FullAA, true, true); pm.render(c, p5, t); CHECK(pm.buttons().size() == 5 && !findBtn(pm, ID_PRECOND));   // feature off -> no Precondition tile
        // everything on (Energy + Precondition): 7 identical tiles, 2 separators, 436 px, centred (README: x 303 at 1042, 129 at 694)
        Model p7 = mk(Mode::FullAA, true, true); p7.precond_shown = true; p7.energy_shown = true; pm.render(c, p7, t); save("bar-full", c, bg);
        CHECK(pm.buttons().size() == 7 && pm.barRect().w == 436 && pm.barRect().x == (W - 436) / 2 && pm.barRect().y == 12);
        { std::vector<int> xs; for (auto& b : pm.buttons()) { CHECK(b.rect.w == 52 && b.rect.h == 52); xs.push_back(b.rect.x); }
          std::sort(xs.begin(), xs.end()); for (size_t i = 1; i < xs.size(); ++i) CHECK(xs[i] - xs[i - 1] == 56 || xs[i] - xs[i - 1] == 56 + 13 + 4);   // 4 px gap, or a separator group
          const Rect hr = handleRect(W, H); CHECK(pm.barRect().x >= hr.x && pm.barRect().x + pm.barRect().w <= hr.x + hr.w); }
        CHECK(!findBtn(pm, ID_CAM_FLIP) && !findBtn(pm, ID_CAM_MIRROR));                                               // no Flip / Mirror in the bar
    }

    // ---- Settings: opaque page, X left, Debug right, all five start screens, no auto-hide, no driving lock ----
    Model md = mk(Mode::Pip, true, true); md.moving = true; md.build = "buildroot-20250101";
    m.hide(); m.open(); m.render(c, md, t);
    it = m.activate(ID_SETTINGS, md); CHECK(m.screen() == Screen::Settings);
    md.prefs.start_mode = Mode::Pip; md.prefs.pip_corner = Corner::BR; md.prefs.pip_size = PipSize::M; md.prefs.split_ratio = 0.5;
    m.render(c, md, t); save("settings", c, bg);
    { const UiButton* x = findBtn(m, ID_CLOSE); const UiButton* dbg = findBtn(m, ID_DEBUG);
      CHECK(x && dbg && x->rect.x < dbg->rect.x && x->rect.x < W / 3 && dbg->rect.x > W / 2);                                       // X left, Debug right
      CHECK(alphaAt(c, 2, 2) == 255 && near(px(c, 2, H / 2), 0x1A, 0x21, 0x30, 2));                                                 // flat navy page (nothing shows through)
      CHECK(x->rect.w == 52 && x->rect.h == 52 && dbg->rect.h == 52 && x->rect.y + x->rect.h <= G(84, 64));                         // header 84 / 64
      CHECK(m.pageBottom() <= H - G(56, 48) - G(48, 32)); }                                                                           // content ends above the footer band, with room to spare
    { Model sd = md; sd.split_drag_enabled = true; m.render(c, sd, t); save("settings-splitdrag", c, bg); CHECK(m.pageBottom() <= H - G(56, 48) - G(48, 32)); m.render(c, md, t); }   // longer Split hint
    for (int id : {ID_START_AA, ID_START_CAM, ID_START_SPLIT, ID_START_PIP, ID_START_LAST, ID_THEME_AUTO, ID_THEME_DARK, ID_THEME_LIGHT}) CHECK(findBtn(m, id));
    CHECK(!findBtn(m, ID_START_SETTINGS));
    { const UiButton* v = findBtn(m, ID_GPS_VEHICLE); const UiButton* ph = findBtn(m, ID_GPS_PHONE); CHECK(v && ph && v->rect.y == ph->rect.y && v->rect.x < ph->rect.x);   // GPS source row, Vehicle selected by default
      it = m.activate(ID_GPS_PHONE, md); CHECK(it.kind == Intent::SetGpsSource && it.i == 1); }                                                                                            // "start on Settings" is no longer offered
    { const UiButton* a = findBtn(m, ID_START_AA); const UiButton* l = findBtn(m, ID_START_LAST); const UiButton* t3 = findBtn(m, ID_SPLIT_33);
      CHECK(a && l && a->rect.y == l->rect.y && a->rect.x < l->rect.x && a->rect.x == G(48, 24) && l->rect.x + l->rect.w == W - G(48, 24));   // full-width segmented control
      CHECK(a->rect.h == 52 && std::abs(a->rect.w - l->rect.w) <= 4);                                                              // equal segments
      CHECK(t3 && t3->rect.x == G(48, 24) && t3->rect.y > a->rect.y);                                                            // next block below, also full width
      it = m.activate(ID_THEME_LIGHT, md); CHECK(it.kind == Intent::SetTheme && it.i == 2);
      md.light = true; m.render(c, md, t); save("settings-light", c, bg);
      { int sum = 0; for (int dx = -20; dx <= 20; ++dx) sum += px(c, W / 2 + dx, H - G(56, 48) - G(48, 32) / 2)[0]; CHECK(sum / 41 > 200); }   // light page: bright background (the band kept free above the footer)
      md.light = false; }
    it = m.activate(ID_START_CAM, md); CHECK(it.kind == Intent::SetStart && it.i == (int)Mode::FullCam && m.screen() == Screen::Settings);
    it = m.activate(ID_START_AA, md); CHECK(it.kind == Intent::SetStart && it.i == (int)Mode::FullAA);
    it = m.activate(ID_CORNER_TL, md); CHECK(it.kind == Intent::SetCorner && it.i == (int)Corner::TL);
    it = m.activate(ID_SIZE_L, md); CHECK(it.kind == Intent::SetSize && it.i == (int)PipSize::L);
    it = m.activate(ID_SPLIT_67, md); CHECK(it.kind == Intent::SetSplit && it.d > 0.66 && it.d < 0.68);
    it = m.activate(ID_REV_ON, md); CHECK(it.kind == Intent::SetAutoCam && it.i == 1);
    CHECK(!m.tick(t + 10 * 60 * 1000) && m.screen() == Screen::Settings);                                                            // no auto-close, ever
    // a settings page whose start screen is Settings highlights it (and not the mode)
    { Model ss = md; ss.prefs.start_settings = true; m.render(c, ss, t); save("settings-start-settings", c, bg); }
    { Model hw = md; hw.home_wifi = "192.0.2.10"; m.render(c, hw, t); save("settings-home-wifi", c, bg); }   // Home Wi-Fi chip green: on the home network
    { Model np = md; np.phone = false; np.camera = false; m.render(c, np, t); save("settings-nophone", c, bg); }
    m.render(c, md, t);
    // ---- Settings > Experimental: HD calling, hardware video decode, Split divider drag (moved from Debug). X (ID_BACK) returns to Settings ----
    { const UiButton* exb = findBtn(m, ID_EXPERIMENTAL); const UiButton* dbg = findBtn(m, ID_DEBUG);
      CHECK(exb && dbg && exb->rect.x < dbg->rect.x && dbg->rect.x + dbg->rect.w >= exb->rect.x + exb->rect.w);                    // Debug stays rightmost
      it = m.activate(ID_EXPERIMENTAL, md); CHECK(it.kind == Intent::None && m.screen() == Screen::Experimental);
      m.render(c, md, t); save("experimental", c, bg);
      CHECK(findBtn(m, ID_BACK) && findBtn(m, ID_BACK)->rect.x < W / 3);
      // HD calling: 3 segments. The others are toggle rows: the whole row is one hit target carrying the id that asks for the opposite state.
      for (int id : {ID_EXP_HD_OFF, ID_EXP_HD_PROBE, ID_EXP_HD_ON, ID_EXP_HWDEC_ON, ID_EXP_HOMEWIFI_ON, ID_DBG_SPLITDRAG_ON}) CHECK(findBtn(m, id));
      for (int id : {ID_EXP_HWDEC_OFF, ID_EXP_HOMEWIFI_OFF, ID_DBG_SPLITDRAG_OFF}) CHECK(!findBtn(m, id));
      { const UiButton* o = findBtn(m, ID_EXP_HD_OFF); const UiButton* p = findBtn(m, ID_EXP_HD_PROBE); const UiButton* n = findBtn(m, ID_EXP_HD_ON); CHECK(o && p && n && o->rect.x < p->rect.x && p->rect.x < n->rect.x); }
      { const UiButton* r = findBtn(m, ID_EXP_HWDEC_ON); CHECK(r && r->rect.x == G(48, 24) && r->rect.w == W - 2 * G(48, 24) && r->rect.h >= 62); }
      { Model on = md; on.prefs.exp_hw_decode = true; on.prefs.exp_home_wifi = true; m.render(c, on, t); save("experimental-on", c, bg);
        CHECK(findBtn(m, ID_EXP_HWDEC_OFF) && !findBtn(m, ID_EXP_HWDEC_ON) && findBtn(m, ID_EXP_HOMEWIFI_OFF)); CHECK(m.pageBottom() <= H - G(56, 48)); }
      { Model ex = md; ex.prefs.exp_home_wifi = true; m.render(c, ex, t); save("experimental", c, bg); }                         // as the prototype: Home Wi-Fi on
      it = m.activate(ID_EXP_HD_PROBE, md); CHECK(it.kind == Intent::SetExpHdCalling && it.i == 1);
      it = m.activate(ID_EXP_HD_ON, md); CHECK(it.kind == Intent::SetExpHdCalling && it.i == 2);
      it = m.activate(ID_EXP_HD_OFF, md); CHECK(it.kind == Intent::SetExpHdCalling && it.i == 0);
      it = m.activate(ID_EXP_HWDEC_ON, md); CHECK(it.kind == Intent::SetExpHwDecode && it.i == 1);
      it = m.activate(ID_EXP_HWDEC_OFF, md); CHECK(it.kind == Intent::SetExpHwDecode && it.i == 0);
      it = m.activate(ID_EXP_HOMEWIFI_ON, md); CHECK(it.kind == Intent::SetExpHomeWifi && it.i == 1);
      CHECK(findBtn(m, ID_EXP_SPLITCOVER_ON)); it = m.activate(ID_EXP_SPLITCOVER_ON, md); CHECK(it.kind == Intent::SetExpSplitCover && it.i == 1);
      CHECK(findBtn(m, ID_EXP_WAKEZONE_ON)); it = m.activate(ID_EXP_WAKEZONE_ON, md); CHECK(it.kind == Intent::SetExpWakeZone && it.i == 1);
      it = m.activate(ID_DBG_SPLITDRAG_ON, md); CHECK(it.kind == Intent::SetSplitDrag && it.i == 1);
      it = m.activate(ID_DBG_SPLITDRAG_OFF, md); CHECK(it.kind == Intent::SetSplitDrag && it.i == 0);
      for (auto& b : m.buttons()) if (b.id != ID_NONE) CHECK(b.rect.x >= 0 && b.rect.x + b.rect.w <= W && b.rect.y >= 0 && b.rect.y + b.rect.h <= H);   // fits at both geometries
      // footer: left hint (fixed text) and the right-aligned build tag never overlap (footer band centre line)
      Model fe = md; fe.software_line = "buildroot-20250102d, slot B"; m.render(c, fe, t); save("experimental-fit", c, bg);
      auto light = [&](int x, int y) { const uint8_t* p = c.data() + (y * W + x) * 4; return p[0] > 140 && p[1] > 140 && p[2] > 140 && p[2] < 230; };
      int fy = H - G(56, 48) / 2, run = 0, best = 0, lit = 0; for (int x = 0; x < W; x++) lit += light(x, fy) || light(x, fy - 3);
      CHECK(lit > 0);                                                                                     // the probe line really crosses the footer text
      for (int x = G(48, 24) + 2; x < W - G(48, 24) - 2; x++) { if (light(x, fy) || light(x, fy - 3) || light(x, fy + 3)) run = 0; else run++; best = std::max(best, run); }
      CHECK(best >= 16);
      it = m.activate(ID_BACK, md); CHECK(m.screen() == Screen::Settings); }
    // ---- Settings > Connections: Bluetooth (phone radio, bonded phones with a two-tap Forget, the vehicle), Wi-Fi, Reset Bluetooth. Fixed height ----
    { m.render(c, md, t);
      const UiButton* cn = findBtn(m, ID_CONNECTIONS); const UiButton* exb = findBtn(m, ID_EXPERIMENTAL); const UiButton* dbg = findBtn(m, ID_DEBUG);
      CHECK(cn && exb && dbg && cn->rect.x + cn->rect.w <= exb->rect.x && exb->rect.x + exb->rect.w <= dbg->rect.x);     // Connections | Experimental | Debug, none overlapping
      CHECK(cn && cn->rect.h == 52 && cn->rect.y >= 0 && cn->rect.y + cn->rect.h <= G(84, 64));
      { const int titleEnd = G(48, 24) - 12 + 52 + 16 + c.textWidth("Settings", G(24, 20), true); CHECK(cn && titleEnd + 16 <= cn->rect.x); }   // clear of the title
      { int lit = 0; for (int x = G(48, 24) - 12 + 52 + 16 + c.textWidth("Settings", G(24, 20), true) + 2; x < cn->rect.x - 1; ++x) for (int y = 8; y < G(84, 64) - 8; ++y) { const uint8_t* q = px(c, x, y); lit += q[0] > 140 && q[1] > 140 && q[2] > 140; }
        CHECK(lit == 0); }                                                                                                  // nothing drawn between the title and the button
      it = m.activate(ID_CONNECTIONS, md); CHECK(it.kind == Intent::None && m.screen() == Screen::Connections);
      CHECK(m.needsPanel(md) && !m.tick(t + 600000) && m.screen() == Screen::Connections);                                  // opaque page, never times out
      Model cm = md; cm.software_line = "buildroot-20250102d, slot B"; cm.bt_phone_radio = "AA-Bridge"; cm.bt_vehicle_radio = "Pixel"; cm.bt_vehicle_paired = 0;
      { Model::BtDevice a; a.name = "Galaxy S24"; a.addr = "AA:BB:CC:00:11:22"; a.connected = true;
        Model::BtDevice b; b.name = "Phone"; b.addr = "AA:BB:CC:33:44:55"; b.refused = 5; cm.bt_phones = {a, b}; }
      auto light = [&](int x, int y) { const uint8_t* q = px(c, x, y); return q[0] > 140 && q[1] > 140 && q[2] > 140 && q[2] < 230; };
      auto checkPage = [&](const Model& pm, const char* name, int phones) {
        m.render(c, pm, t); save(name, c, bg);
        CHECK(findBtn(m, ID_BACK) && findBtn(m, ID_BACK)->rect.x < W / 3);
        CHECK(m.pageBottom() <= H - G(56, 48));                                                                             // fits above the footer band: no scrolling
        const UiButton* rs = findBtn(m, ID_BT_RESET);
        CHECK(rs && rs->rect.x == G(48, 24) && rs->rect.x + rs->rect.w == W - G(48, 24) && rs->rect.y >= G(84, 64) && rs->rect.y + rs->rect.h <= H - G(56, 48) && rs->rect.h == G(68, 56));
        for (int i = 0; i < phones; ++i) { const UiButton* f = findBtn(m, ID_BT_FORGET0 + i);
          CHECK(f && f->rect.h == 52 && f->rect.x + f->rect.w == W - G(48, 24) && f->rect.y >= G(84, 64) && f->rect.y + f->rect.h <= H - G(56, 48) && (!rs || f->rect.y + f->rect.h < rs->rect.y)); }
        CHECK(!findBtn(m, ID_BT_FORGET0 + phones));
        { const UiButton* pb = findBtn(m, ID_BT_PAIR);                                                                      // "Pair a phone": a full-width row of the Bluetooth section
          CHECK(pb && pb->rect.x == G(48, 24) && pb->rect.x + pb->rect.w == W - G(48, 24) && pb->rect.h >= 52 && pb->rect.y >= G(84, 64) && (!rs || pb->rect.y + pb->rect.h < rs->rect.y));
          const UiButton* f0 = findBtn(m, ID_BT_FORGET0); if (pb && f0) CHECK(pb->rect.y + pb->rect.h <= f0->rect.y); }  // right under the radio row, above the phones
        for (auto& b : m.buttons()) if (b.id != ID_NONE) CHECK(b.rect.x >= 0 && b.rect.x + b.rect.w <= W && b.rect.y >= 0 && b.rect.y + b.rect.h <= H);
        for (auto& a : m.buttons()) for (auto& b : m.buttons()) if (a.id != ID_NONE && b.id != ID_NONE && a.id < b.id) CHECK(!a.rect.intersects(b.rect));
        if (phones >= 2) {                                                                                                  // Forget is hit-testable through the router
          InputRouter r; r.configure(W, H, W, H, W, H); r.setButtons(m.buttons()); r.setLayout(pm.layout); const Rect fr = findBtn(m, ID_BT_FORGET0 + 1)->rect;
          auto hit = r.route(fr.x + fr.w / 2, fr.y + fr.h / 2, Action::Down); CHECK(hit.target == Target::Ui && hit.ui_id == ID_BT_FORGET0 + 1); r.route(fr.x + fr.w / 2, fr.y + fr.h / 2, Action::Up); }
        int fy = H - G(56, 48) / 2, run = 0, best = 0, seen = 0;                                                            // footer: left text and the tag never touch
        for (int x = G(48, 24) + 2; x < W - G(48, 24) - 2; x++) { const bool l = light(x, fy) || light(x, fy - 3) || light(x, fy + 3); seen += l; if (l) run = 0; else run++; best = std::max(best, run); }
        CHECK(seen > 0 && best >= 16);
      };
      checkPage(cm, "connections-unpaired", 2);
      { const Rect f0 = findBtn(m, ID_BT_FORGET0)->rect, f1 = findBtn(m, ID_BT_FORGET0 + 1)->rect;
        CHECK((f1.y + f1.h / 2) - (f0.y + f0.h / 2) > 64); }                                                               // the refused phone's row carries its advice (taller than a bare row)
      it = m.activate(ID_BT_FORGET0 + 1, cm); CHECK(it.kind == Intent::None);                                              // first tap arms only
      m.render(c, cm, t + 1000); save("connections-armed", c, bg);
      { const Rect f1 = findBtn(m, ID_BT_FORGET0 + 1)->rect; CHECK(near(px(c, f1.x + 4, f1.y + f1.h / 2), 0xE5, 0x48, 0x4D, 6)); }   // armed: the same rect, solid red
      CHECK(m.tick(t + 1200));                                                                                              // countdown redraws on this page too
      it = m.activate(ID_BT_FORGET0 + 1, cm); CHECK(it.kind == Intent::BtForget && it.i == 1);                              // second tap within 3 s fires, for that row
      it = m.activate(ID_BT_FORGET0, cm); CHECK(it.kind == Intent::None); m.render(c, cm, t + 5000);
      it = m.activate(ID_BT_FORGET0, cm); CHECK(it.kind == Intent::None);                                                  // late second tap re-arms only
      it = m.activate(ID_BT_RESET, cm); CHECK(it.kind == Intent::None);
      it = m.activate(ID_BT_RESET, cm); CHECK(it.kind == Intent::BtReset);
      CHECK(m.activate(ID_BT_FORGET0 + 3, cm).kind == Intent::None && m.activate(ID_BT_FORGET0 + 3, cm).kind == Intent::None);   // no such row: nothing
      m.render(c, cm, t + 9000); m.activate(ID_BT_RESET, cm); m.render(c, cm, t + 9500); save("connections-reset-armed", c, bg); CHECK(m.tick(t + 20000)); m.render(c, cm, t + 20000);   // the arm expires by itself
      { Model pd = cm; pd.bt_vehicle_paired = 1; pd.bt_vehicle_name = "Ford F-150 Lightning"; pd.bt_vehicle_connected = true; pd.home_wifi = "192.0.2.10";
        checkPage(pd, "connections-paired", 2);
        { const Rect f0 = findBtn(m, ID_BT_FORGET0)->rect, f1 = findBtn(m, ID_BT_FORGET0 + 1)->rect; CHECK((f1.y + f1.h / 2) - (f0.y + f0.h / 2) > 64); }
        pd.light = true; checkPage(pd, "connections-light", 2); }
      { Model nv = cm; nv.bt_vehicle_paired = -1; nv.bt_vehicle_radio.clear(); nv.bt_phones.clear(); checkPage(nv, "connections-empty", 0); }
      { Model mn = cm; mn.bt_vehicle_paired = 1; mn.bt_vehicle_name = "Ford F-150 Lightning";
        for (int i = 0; i < 3; ++i) { Model::BtDevice d; d.name = i == 0 ? "Pixel 9a" : i == 1 ? "Galaxy Z Fold6" : "Moto G Stylus"; d.addr = "AA:BB:CC:DD:EE:0" + std::to_string(i); d.refused = i == 1 ? 4 : 0; mn.bt_phones.push_back(d); }
        m.render(c, mn, t); int shown = 0; while (findBtn(m, ID_BT_FORGET0 + shown)) ++shown;
        CHECK(shown >= 1 && shown <= 3); checkPage(mn, "connections-many", shown); }
      // ---- Pair a phone: one tap -> Intent::BtPair; the open window shows "Visible for pairing: m:ss left" and redraws once a second ----
      { m.render(c, cm, t); it = m.activate(ID_BT_PAIR, cm); CHECK(it.kind == Intent::BtPair);
        it = m.activate(ID_BT_PAIR, cm); CHECK(it.kind == Intent::BtPair);                                                // again: fine (extends the window)
        Model pw = cm; pw.bt_pairing = 1; pw.bt_pair_until_ms = t + 161000;
        checkPage(pw, "connections-pairing", 2);
        CHECK(!m.tick(t + 500) && m.tick(t + 1000));                                                                        // 2:41 -> 2:40
        m.render(c, pw, t + 1000); CHECK(!m.tick(t + 1500));
        Model pv = pw; pv.light = true; checkPage(pv, "connections-pairing-light", 2);
        m.render(c, pw, t + 162000); CHECK(!m.tick(t + 170000));                                                            // ran out: shown as hidden, no more ticking
        Model ph = cm; ph.bt_pairing = 0; checkPage(ph, "connections-hidden", 2); CHECK(!m.tick(t + 1000));
        Model pn = cm; pn.bt_pairing = 2; pn.bt_phones.clear(); checkPage(pn, "connections-nophone", 0);
        Model pm3 = pw; pm3.bt_vehicle_paired = 1; pm3.bt_vehicle_name = "Ford F-150 Lightning";
        for (int i = 0; i < 3; ++i) { Model::BtDevice d; d.name = "Phone " + std::to_string(i); d.addr = "AA:BB:CC:DD:EE:1" + std::to_string(i); d.refused = i == 1 ? 4 : 0; pm3.bt_phones.push_back(d); }
        m.render(c, pm3, t); int shown = 0; while (findBtn(m, ID_BT_FORGET0 + shown)) ++shown;
        CHECK(shown >= 1 && shown <= 3); checkPage(pm3, "connections-pairing-many", shown);
        it = m.activate(ID_BT_PAIR, pm3); CHECK(it.kind == Intent::BtPair); }
      it = m.activate(ID_BACK, cm); CHECK(m.screen() == Screen::Settings); }
    // Debug page: X left goes back to Settings
    it = m.activate(ID_DEBUG, md); CHECK(it.kind == Intent::OpenDebug && m.screen() == Screen::Debug);
    md.truck_line1 = "Gear P   Parking brake on   Speed 0 km/h"; md.truck_line2 = "Driving status 0   Night no   Sent to phone: 0 / day"; md.status = "Phone connected  |  Camera OK";
    md.vehicle_kv = {{"Gear", "P"}, {"Parking brake", "On"}, {"Speed", "0 km/h"}, {"Driving status", "0"}, {"Night", "No"}, {"Sent to phone", "0 / day"}, {"Camera", "1280x720"}, {"CPU", "44 \xc2\xb0" "C"}, {"Phone", "Session up"}};
    md.software_line = "buildroot-20250101, slot A";
    m.render(c, md, t); save("debug-plain", c, bg); CHECK(findBtn(m, ID_BACK) && findBtn(m, ID_BACK)->rect.x < W / 3);
    CHECK(m.pageBottom() <= H - G(56, 48));
#ifdef AA_BRIDGE_DEBUG_SENSORS   // bench/test builds: simulated gear + driving status rows
    for (int id : {ID_DBG_GEAR_T, ID_DBG_GEAR_P, ID_DBG_GEAR_R, ID_DBG_GEAR_D, ID_DBG_DRV_T, ID_DBG_DRV_PARKED, ID_DBG_DRV_MOVING, ID_DBG_NIGHT_T, ID_DBG_NIGHT_DAY, ID_DBG_NIGHT_NIGHT}) CHECK(findBtn(m, id));
    it = m.activate(ID_DBG_GEAR_R, md); CHECK(it.kind == Intent::SetDbgGear && it.i == 2);
    it = m.activate(ID_DBG_GEAR_T, md); CHECK(it.kind == Intent::SetDbgGear && it.i == 0);
    it = m.activate(ID_DBG_DRV_MOVING, md); CHECK(it.kind == Intent::SetDbgDriving && it.i == 2);
    it = m.activate(ID_DBG_DRV_T, md); CHECK(it.kind == Intent::SetDbgDriving && it.i == 0);
#else            // release builds: only the night row; the gear / driving rows and their intents do not exist
    for (int id : {ID_DBG_NIGHT_T, ID_DBG_NIGHT_DAY, ID_DBG_NIGHT_NIGHT}) CHECK(findBtn(m, id));
    for (int id : {ID_DBG_GEAR_T, ID_DBG_GEAR_P, ID_DBG_GEAR_R, ID_DBG_GEAR_D, ID_DBG_DRV_T, ID_DBG_DRV_PARKED, ID_DBG_DRV_MOVING}) { CHECK(!findBtn(m, id)); CHECK(m.activate(id, md).kind == Intent::None); }
#endif
    it = m.activate(ID_DBG_NIGHT_NIGHT, md); CHECK(it.kind == Intent::SetDbgNight && it.i == 2);
    { for (auto& b : m.buttons()) if (b.id >= ID_DBG_GEAR_T) CHECK(b.rect.x >= 0 && b.rect.x + b.rect.w <= W && b.rect.y + b.rect.h <= H - G(56, 48) && b.rect.h >= 52); }   // all above the footer, touch size
    { Model ov = md; ov.prefs.dbg_gear = 2; ov.prefs.dbg_driving = 2; ov.prefs.dbg_night = 2; m.render(c, ov, t); save("debug-overrides", c, bg); }
    m.render(c, md, t);
    CHECK(!m.tick(t + 600000) && m.screen() == Screen::Debug);
    // restart / reboot buttons: present, bottom of the page, two taps within 3 s to fire, a late second tap only re-arms
    { m.render(c, md, t); auto* rb = findBtn(m, ID_DBG_RESTART); auto* bb = findBtn(m, ID_DBG_REBOOT);
      CHECK(rb && bb && rb->rect.y > H / 2 && rb->rect.x < bb->rect.x && rb->rect.y == bb->rect.y && rb->rect.h == G(68, 56));
      const Rect before = rb->rect; const uint8_t* rest = px(c, before.x + 6, before.y + before.h / 2); const bool restDark = rest[0] < 100;
      it = m.activate(ID_DBG_RESTART, md); CHECK(it.kind == Intent::None);                                      // first tap arms only
      m.render(c, md, t + 1000); save("debug-armed", c, bg);
      { const Rect after = findBtn(m, ID_DBG_RESTART)->rect;                                                     // two-tap confirm IN PLACE: identical rectangle
        CHECK(after.x == before.x && after.y == before.y && after.w == before.w && after.h == before.h && findBtn(m, ID_DBG_REBOOT)->rect.x == bb->rect.x);
        CHECK(restDark && near(px(c, after.x + 6, after.y + after.h / 2), 0xE5, 0x48, 0x4D, 6));                // dark at rest, solid red when armed
        // countdown line along the bottom edge: ~2/3 of the width left after 1 s
        int line = 0; for (int x = after.x; x < after.x + after.w; ++x) line += px(c, x, after.y + after.h - 2)[1] > 200;
        CHECK(std::abs(line - after.w * 2 / 3) <= 6); }
      CHECK(m.tick(t + 1200));                                                                                   // the countdown asks for redraws while armed
      it = m.activate(ID_DBG_RESTART, md); CHECK(it.kind == Intent::SysRestart);                                // second tap within 3 s fires
      it = m.activate(ID_DBG_REBOOT, md); CHECK(it.kind == Intent::None); m.render(c, md, t + 5000);
      it = m.activate(ID_DBG_REBOOT, md); CHECK(it.kind == Intent::None);                                       // 4.5 s later: window expired -> re-armed, not fired
      it = m.activate(ID_DBG_REBOOT, md); CHECK(it.kind == Intent::SysReboot);
      it = m.activate(ID_DBG_RESTART, md); CHECK(it.kind == Intent::None); CHECK(m.tick(t + 9000));           // disarm after 3 s asks for a redraw
      m.render(c, md, t + 9000); }
    // full-screen camera bar must exist with the Energy page enabled too (regression: "&& !energy_shown" hid Fit/Mirror/Flip/Reset)
    { Menu mc(W, H); Model cm = mk(Mode::FullCam, false, true); cm.energy_shown = true; mc.render(c, cm, t);
      for (int id : {ID_CAM_FIT, ID_CAM_MIRROR, ID_CAM_FLIP, ID_CAM_RESET}) CHECK(findBtn(mc, id)); }
    // ---- Energy page (driving / plugged in): opaque navy page, bar on top (full page: it stays), hero from the "Battery" row, list rows above the footer ----
    {   const char* F = "\xc2\xb0" "F";
        auto row = [](const char* l, const char* v, const char* u, int lv = 0) { Model::EnergyRow r; r.label = l; r.value = v; r.unit = u; r.level = lv; return r; };
        Model ed = mk(Mode::Energy, true, true); ed.energy_shown = true; ed.precond_shown = true; ed.moving = true; ed.build = "buildroot-20250101";
        ed.energy_big_a_label = "Power"; ed.energy_big_a = "+12.3 kW"; ed.energy_big_b_label = "mi/kWh (30 s)"; ed.energy_big_b = "2.4";
        ed.energy_rows = {row("Battery", "64", "%"), row("Energy remaining", "62.0", "kWh"), row("Pack temperature", "88", F), row("Preconditioning", "off", ""), row("Thermal mode", "Off", ""),
            row("12 V battery", "12.41", "V"), row("12 V current", "+2", "A"), row("12 V charge", "56", "%", 2), row("Battery health", "98", "%"), row("Pack min / max", "86 / 90", F),
            row("Coolant inlet", "79", F), row("Heater", "Cabin  1.8 kW", "", 1), row("Pack voltage", "371", "V"), row("Pack current", "-34", "A"), row("Capacity", "218.6", "Ah"),
            row("Lifetime throughput", "9840", "Ah"), row("Module spread", "0.42", "%"), row("Module V min / avg", "3.81 / 3.83", "V"), row("Motor / inverter", "118 / 104", F),
            row("12 V age", "412", "days"), row("Outside / cabin", "44 / 61", F), row("Odometer", "14382", "mi"), row("Speed source", "vehicle link", "", -1)};
        ed.energy_link = "OBD: 3120 replies, 0 errors";
        Model ec = ed; ec.moving = false; ec.energy_big_a_label = "Charging"; ec.energy_big_a = "9.4 kW"; ec.energy_big_b_label = "Battery / target"; ec.energy_big_b = "62% to 90%";
        ec.energy_rows = {row("Charge state", "Charging", "", 1), row("Charger offers", "48 A", ""), row("Drawing", "39 A @ 240 V", ""), row("Into the pack", "25.6 A @ 365 V", ""),
            row("Pack allows", "9.6", "kW"), row("Charger max", "9.6", "kW"), row("Pack asks for", "26 A / 371 V", ""), row("Coupler temp", "68", F), row("Energy remaining", "81.2", "kWh"),
            row("Pack temperature", "75", F), row("Pack min / max", "73 / 77", F), row("Thermal mode", "Off", ""), row("Coolant inlet", "70", F), row("12 V battery", "13.62 V  +14 A", ""),
            row("Battery health", "98", "%"), row("Outside / cabin", "44 / 61", F)};
        ec.energy_link = "OBD: charging view, 1842 replies";
        for (int k = 0; k < 2; ++k) {
            const Model& em = k ? ec : ed; Menu me(W, H); me.render(c, em, t + 100000);                            // nobody touched: the bar still shows on this full page
            save(k ? "energy-charging" : "energy-driving", c, bg);
            CHECK(me.needsPanel(em) && alphaAt(c, 2, 2) == 255 && near(px(c, 2, H - 70), 0x1A, 0x21, 0x30, 2));
            CHECK(findBtn(me, ID_MODE_ENERGY) && near(px(c, findBtn(me, ID_MODE_ENERGY)->rect.x + 26, findBtn(me, ID_MODE_ENERGY)->rect.y + 3), 0x2F, 0x80, 0xFF));   // Energy tile selected
            CHECK(me.barRect().y + me.barRect().h <= G(84, 64) + 18);                                               // the bar stays in the header band (above the hero numbers)
            auto light = [&](int x, int y) { const uint8_t* p = px(c, x, y); return p[0] > 140 && p[1] > 140 && p[2] > 140 && p[2] < 230; };
            int fy = H - G(56, 48) / 2, run = 0, best = 0, seen = 0; for (int x = G(48, 24) + 2; x < W - G(48, 24) - 2; x++) { const bool l = light(x, fy) || light(x, fy - 3); seen += l; if (l) run = 0; else run++; best = std::max(best, run); }
            CHECK(seen > 0 && best >= 16);
            int rule = 0; for (int x = 0; x < W; ++x) rule += !near(px(c, x, H - G(56, 48) - 3), 0x1A, 0x21, 0x30, 3);  // nothing drawn in the 4 px above the footer rule
            CHECK(rule == 0);
        }
        { Model el = ed; el.light = true; Menu me(W, H); me.render(c, el, t); save("energy-light", c, bg); CHECK(px(c, 2, H / 2)[0] > 200); }
    }
    // text never runs under the segments / the build tag (Driving status hint; footer vs "buildroot-... slot B"): probe pixels for light text
    { Model up = md; up.software_line = "buildroot-20250102d, slot B"; m.render(c, up, t); save("debug-fit", c, bg);
      auto light = [&](int x, int y) { const uint8_t* p = c.data() + (y * W + x) * 4; return p[0] > 140 && p[1] > 140 && p[2] > 140 && p[2] < 230; };   // dim/white text, not the blue accent
      auto* v = findBtn(m, ID_DBG_DRV_T);
#ifdef AA_BRIDGE_DEBUG_SENSORS
      CHECK(v);
#else
      CHECK(!v); v = findBtn(m, ID_DBG_NIGHT_T); CHECK(v);   // vehicle builds: no driving-status row; probe the night row instead
#endif
      int lit = 0; for (int y = v->rect.y; y < v->rect.y + v->rect.h; y += 2) for (int x = v->rect.x - 14 * sc; x < v->rect.x - 2 * sc; x += 2) lit += light(x, y);
      CHECK(lit == 0);                                                                                   // the gap left of the first segment is empty
      auto* rb = findBtn(m, ID_DBG_RESTART); CHECK(rb && rb->rect.y + rb->rect.h <= H - G(56, 48));               // RECOVERY above the footer band
      // footer row: between the end of the left text and the right-aligned tag there must be a clear gap: scan for a run of >= 16 px without text
      int fy = H - G(56, 48) / 2, run = 0, best = 0, seen = 0; for (int x = G(48, 24) + 2; x < W - G(48, 24) - 2; x++) { const bool l = light(x, fy) || light(x, fy - 3) || light(x, fy + 3); seen += l; if (l) run = 0; else run++; best = std::max(best, run); }
      CHECK(seen > 0 && best >= 16); }
    // A/B image: build + slot in the footer; a staged update adds "Restart into <ver>" to the RECOVERY row; everything must still fit the page
    { Model up = md; up.software_line = "buildroot-20250101, slot A"; up.update_staged = "buildroot-20250115";
      m.render(c, up, t); save("debug-update", c, bg);
      auto* ap = findBtn(m, ID_DBG_APPLY_UPDATE); auto* rb = findBtn(m, ID_DBG_RESTART); auto* bb = findBtn(m, ID_DBG_REBOOT);
      CHECK(ap && rb && bb && ap->rect.y == rb->rect.y && ap->rect.x < rb->rect.x && rb->rect.x < bb->rect.x);        // same row: Restart into | Restart bridge | Reboot Pi
      CHECK(std::abs(ap->rect.w - bb->rect.w) <= 3 && ap->rect.x == G(48, 24) && bb->rect.x + bb->rect.w == W - G(48, 24));   // three equal buttons, full width
      { Model ar = up; ar.update_line = "Update ready: buildroot-20250115"; ar.update_hint = "Running buildroot-20250101, slot A. Nothing restarts by itself."; Menu mz(W, H); mz.setScreen(Screen::Debug); mz.render(c, ar, t); const Rect b0 = findBtn(mz, ID_DBG_RESTART)->rect;
        mz.activate(ID_DBG_RESTART, ar); mz.render(c, ar, t + 1000); save("debug-confirm", c, bg); const Rect b1 = findBtn(mz, ID_DBG_RESTART)->rect;
        CHECK(b0.x == b1.x && b0.y == b1.y && b0.w == b1.w && b0.h == b1.h); }
      { Model pr = up; pr.update_line = "Update ready: buildroot-20250115"; pr.update_hint = "Running buildroot-20250101, slot A. Nothing restarts by itself."; m.render(c, pr, t); save("debug", c, bg);
        CHECK(m.pageBottom() <= H - G(56, 48)); }
      for (auto& b : m.buttons()) if (b.id >= ID_DBG_GEAR_T) CHECK(b.rect.y + b.rect.h <= H && b.rect.x + b.rect.w <= W && b.rect.x >= 0);   // nothing pushed off the page (either edge)
      it = m.activate(ID_DBG_APPLY_UPDATE, up); CHECK(it.kind == Intent::None);                                     // first tap arms
      it = m.activate(ID_DBG_APPLY_UPDATE, up); CHECK(it.kind == Intent::SysApplyUpdate);                           // second tap fires
      up.update_staged.clear(); m.render(c, up, t); CHECK(!findBtn(m, ID_DBG_APPLY_UPDATE)); }                       // no update staged: no button
    // SOFTWARE row (replaces the old Debug EXPERIMENTS section): a live fetch/stage status from UiController, no segments; RECOVERY stays fully visible
    { Model up = md; m.render(c, up, t);                                                                            // no /run/aab-update-status: Menu's own default
      CHECK(findBtn(m, ID_DBG_RESTART) && findBtn(m, ID_DBG_REBOOT)); }
    { Model up = md; up.update_line = "Downloading 42 %"; up.update_hint = "110 of 260 MB - buildroot-20250115";
      m.render(c, up, t); save("debug-update-downloading", c, bg); CHECK(m.pageBottom() <= H - G(56, 48));
      for (auto& b : m.buttons()) if (b.id >= ID_DBG_GEAR_T) CHECK(b.rect.y + b.rect.h <= H && b.rect.x + b.rect.w <= W && b.rect.x >= 0 && b.rect.y >= 0);   // still fits
      auto* rb = findBtn(m, ID_DBG_RESTART); auto* bb = findBtn(m, ID_DBG_REBOOT); CHECK(rb && bb && rb->rect.y + rb->rect.h <= H && bb->rect.y + bb->rect.h <= H); }
    { Model up = md; up.update_line = "Ready: buildroot-20250115"; up.update_hint = "Restart into it below (two taps)"; up.update_staged = "buildroot-20250115";
      m.render(c, up, t); save("debug-update-staged", c, bg);
      auto* ap = findBtn(m, ID_DBG_APPLY_UPDATE); auto* rb = findBtn(m, ID_DBG_RESTART); auto* bb = findBtn(m, ID_DBG_REBOOT);
      CHECK(ap && rb && bb && ap->rect.y + ap->rect.h <= H && ap->rect.x + ap->rect.w <= W && ap->rect.x >= 0 && rb->rect.y + rb->rect.h <= H && rb->rect.x >= 0 && bb->rect.y + bb->rect.h <= H && bb->rect.x >= 0); }
    m.activate(ID_BACK, md); CHECK(m.screen() == Screen::Settings);
    // X closes Settings
    m.activate(ID_CLOSE, md); CHECK(m.screen() == Screen::Hidden);
    // start on Settings: the page can be opened with no state underneath
    { Menu ms(W, H); ms.openSettings(); Model nn = mk(Mode::FullAA, false, false); ms.render(c, nn, t); CHECK(ms.screen() == Screen::Settings && c.data()[3] == 255); }

    // ---- router integration: while idle EVERY touch (right edge included) is the phone's; while awake only the pill buttons are ours ----
    { Menu mm(W, H); mm.render(c, aa, t);
      InputRouter r; r.configure(W, H, W, H, W, H); r.setButtons(mm.buttons()); r.setLayout(aa.layout);
      auto hit = r.route(W - 20, H / 2, Action::Down); CHECK(hit.target == Target::Phone); r.route(W - 20, H / 2, Action::Up);
      hit = r.route(300, 300, Action::Down); CHECK(hit.target == Target::Phone); r.route(300, 300, Action::Up); }

    std::printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails != 0;
}
