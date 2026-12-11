#include "Menu.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include "Placeholder.h"
#include "IconData.h"

namespace ui {

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Palette (flat navy design). Dark is the design; light is a plain inversion for the day theme.
// ---------------------------------------------------------------------------------------------------------------------------------------------
struct Menu::Pal {
    Color bg, surf, surf2, track, tgt, line, line2, text, dim, off, tileIc, acc, accT, bat, ok, okT, warn, warnT, danger, dangerBg, dangerFg, dangerFg2,
          armedFg2, barBg, paneBtn, onAcc, shade;
};
static constexpr Color hex(uint32_t v, uint8_t a = 255) { return Color{(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, a}; }
static const Menu::Pal kDark{
    hex(0x1A2130), hex(0x232C3C), hex(0x2C3647), hex(0x344057), hex(0x4A5A78), hex(0xFFFFFF, 26), hex(0xFFFFFF, 41), hex(0xF1F4F9), hex(0x9AA6B9),
    hex(0x5D687C), hex(0xC9D2E0), hex(0x2F80FF), hex(0x6FA8FF), hex(0x2F6BFF), hex(0x3CC37A), hex(0x0E1A12), hex(0xF2B53A), hex(0x1E1500), hex(0xE5484D),
    hex(0x3B2431), hex(0xFFB3AE), hex(0xC98E92), hex(0xFFE0E1), hex(0x141A26, 242), hex(0x141A26, 204), hex(0xFFFFFF), hex(0x000000, 150)};
static const Menu::Pal kLight{
    hex(0xF2F4F7), hex(0xFFFFFF), hex(0xE3E7EE), hex(0xD5DBE5), hex(0xAEB9CC), hex(0x000000, 28), hex(0x000000, 41), hex(0x111418), hex(0x5A6474),
    hex(0x9AA3B2), hex(0x3A4352), hex(0x2F80FF), hex(0x1F63D6), hex(0x2F6BFF), hex(0x2EA866), hex(0xFFFFFF), hex(0xF2B53A), hex(0x1E1500), hex(0xE5484D),
    hex(0xFBE3E4), hex(0xB4232A), hex(0xA0585C), hex(0xFFE0E1), hex(0xF6F7F9, 242), hex(0x141A26, 204), hex(0xFFFFFF), hex(0x000000, 110)};

enum Icon { ICON_NONE, ICON_AA, ICON_CAM, ICON_SPLIT, ICON_PIP, ICON_GEAR, ICON_MAX, ICON_CLOSE, ICON_FIT, ICON_FILL, ICON_MIRROR, ICON_FLIP, ICON_ZOOM, ICON_ZONE, ICON_PRECOND, ICON_RESET, ICON_ENERGY,
            ICON_CHEV, ICON_CHECK, ICON_BANG };
enum Style { ST_BUTTON = 0, ST_SEGMENT, ST_PANE, ST_TILE, ST_CHIP, ST_HEADER, ST_ROW, ST_TOGGLE, ST_DANGER, ST_XBTN, ST_DANGER_SM };   // ST_DANGER_SM: one-line two-tap button inside a list row

int Menu::G(int a1080, int a720) const {
    const double k = std::clamp((H_ - 720) / 360.0, 0.0, 1.0);
    return a720 + (int)std::lround((a1080 - a720) * k);
}
static int lh(int px) { return (int)std::lround(px * 1.25); }                  // CSS line-height 1.25
static int capY(int top, int px) { return top + (int)std::lround(px * 0.57); }  // centre of the capitals of a 1.25 line box whose top is `top` (Lato typo metrics, as the browser lays it out)
static int capB(int base, int px) { return base - (int)std::lround(px * 0.36); } // ...of a line whose baseline is `base`

// Greedy word wrap. Never shortens: a word longer than the width gets a line of its own (the page layouts are sized so this does not happen).
static std::vector<std::string> wrap(const Canvas& c, const std::string& s, int px, int maxw, bool bold = false) {
    std::vector<std::string> out; std::string cur; size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(' ', i); if (j == std::string::npos) j = s.size();
        const std::string w = s.substr(i, j - i), t = cur.empty() ? w : cur + " " + w;
        if (!cur.empty() && c.textWidth(t, px, bold) > maxw) { out.push_back(cur); cur = w; } else cur = t;
        i = j + 1;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
static const Canvas& meas() { static Canvas c(1, 1); return c; }

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Which layers carry content
// ---------------------------------------------------------------------------------------------------------------------------------------------
bool Menu::needsPanel(const Model& m) const {
    if (page(screen_) || screen_ == Screen::ZoneEdit) return true;
    const Layout& L = m.layout;
    if ((L.phone.visible && !L.phone.live && !m.base_art) || (L.camera.visible && !L.camera.live)) return true;   // placeholder art in the overlay somewhere
    return m.mode != Mode::FullAA;                                                                   // camera bar / window buttons / Energy page
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Build: widgets (hit areas) for the current state
// ---------------------------------------------------------------------------------------------------------------------------------------------
void Menu::build(const Model& m, int64_t now) {
    widgets_.clear(); labels_.clear(); buttons_.clear(); bar_divs_.clear(); bar_ = {};
    mode_ = m.mode;
    auto add = [&](int id, Rect r, std::string label, int px, bool sel, bool en, int icon = ICON_NONE, int style = ST_BUTTON) {
        widgets_.push_back({id, r, std::move(label), px, sel, en, icon, style});
    };
    const Layout& L = m.layout;

    if (screen_ == Screen::Hidden || screen_ == Screen::Home) {
        const bool barUp = barOpen(m) && !m.split_dragging;               // no bar while the divider is dragged: the overlay must stay tiny
        // ---- control bar geometry first (the window buttons dodge it) ----
        struct B { int id; int ic; Mode md; bool isMode; bool sepBefore; };
        std::vector<B> bs = {{ID_MODE_AA, ICON_AA, Mode::FullAA, true, false}, {ID_MODE_CAM, ICON_CAM, Mode::FullCam, true, false},
            {ID_MODE_PIP, ICON_PIP, Mode::Pip, true, false}, {ID_MODE_SPLIT, ICON_SPLIT, Mode::Split, true, false}};
        if (m.energy_shown) bs.push_back({ID_MODE_ENERGY, ICON_ENERGY, Mode::Energy, true, false});
        if (m.precond_shown) bs.push_back({ID_PRECOND, ICON_PRECOND, Mode::FullAA, false, true});
        bs.push_back({ID_SETTINGS, ICON_GEAR, Mode::FullAA, false, true});
        int nsep = 0; for (const auto& b : bs) nsep += b.sepBefore;
        const int bw = barWidth((int)bs.size(), nsep), bx = (W_ - bw) / 2, by = kBarTop;
        bar_ = {bx, by, bw, barHeight()};
        // ---- camera window buttons (PiP: Max, Close) in the pane's bottom-right corner; Split has none ----
        const bool awake = awakeAt(now) || screen_ == Screen::Home;      // window buttons only for a few seconds after a touch
        if (awake && !m.prefs.pip_drag && m.mode == Mode::Pip && L.camera.visible && !L.camera.rect.empty()) {   // hidden while dragging: nothing to redraw per step
            const Rect cr = L.camera.rect;
            const int sz = kBarTile, gp = 8, in = 10, gw = 2 * sz + gp;
            Rect grp{cr.x + cr.w - in - gw, cr.y + cr.h - in - sz, gw, sz};
            if (barUp && grp.intersects(bar_)) grp.x = cr.x + in;             // a small PiP pushed up under the bar: use the bottom-left corner instead
            if (barUp && grp.intersects(bar_) && cr.y + cr.h + 8 + sz <= H_) { grp.x = cr.x + cr.w - gw; grp.y = cr.y + cr.h + 8; }   // both under it: just below the pane
            add(ID_PANE_MAX, {grp.x, grp.y, sz, sz}, "", 0, false, true, ICON_MAX, ST_PANE);
            add(ID_PANE_CLOSE, {grp.x + sz + gp, grp.y, sz, sz}, "", 0, false, true, ICON_CLOSE, ST_PANE);
        }
        // ---- full-screen camera bar: three toggles | two actions ----
        if (m.mode == Mode::FullCam) {
            const Prefs& p = m.prefs;
            const int mg = G(16, 12), gp = 8, div = G(16, 12), n = 5, cw = (W_ - 2 * mg - (n - 1) * gp - div) / n, ch = G(88, 76), y = H_ - G(20, 16) - ch;
            const bool zoomed = p.cam_zoom > 1.01;
            struct C { int id; const char* l; int ic; bool sel, en; } cs[n] = {
                {ID_CAM_FIT, p.cam_fill ? "Fill screen" : "Fit", p.cam_fill ? ICON_FILL : ICON_FIT, p.cam_fill, true},
                {ID_CAM_MIRROR, "Mirror", ICON_MIRROR, p.cam_mirror, true},
                {ID_CAM_FLIP, "Flip", ICON_FLIP, p.cam_flip, true},
                {ID_CAM_RESET, "Reset view", ICON_RESET, false, zoomed},
                {ID_CAM_ZONE, "Safe zone", ICON_ZONE, !p.roi.full(), m.camera}};
            for (int i = 0; i < n; ++i) add(cs[i].id, {mg + i * (cw + gp) + (i >= 3 ? div : 0), y, cw, ch}, cs[i].l, fLabel(), cs[i].sel, cs[i].en, cs[i].ic, ST_CHIP);
        }
        // ---- split divider grip ----
        if (m.split_drag_enabled && m.mode == Mode::Split && !L.split_handle.empty()) add(ID_SPLIT_HANDLE, L.split_handle, "", 0, m.split_dragging, true, ICON_NONE, ST_BUTTON);
        // ---- the control bar tiles (on top of everything: added last, so they win the hit test) ----
        if (barUp) {
            int x = bx + 1 + kBarPad; const int y = by + 1 + kBarPad;
            for (size_t i = 0; i < bs.size(); ++i) {
                if (bs[i].sepBefore) { x += kBarSepMargin; bar_divs_.push_back({x, y + (kBarTile - 32) / 2, 1, 32}); x += 1 + kBarSepMargin + kBarGap; }
                const bool sel = bs[i].id == ID_PRECOND ? m.precond != 0 : (bs[i].isMode && m.mode == bs[i].md);
                add(bs[i].id, {x, y, kBarTile, kBarTile}, "", 0, sel, true, bs[i].ic, ST_TILE);
                x += kBarTile + kBarGap;
            }
        } else bar_ = {};
    } else if (page(screen_)) {
        add(ID_NONE, {0, 0, W_, H_}, "", 0, false, true);                      // opaque page: swallows every touch that hits nothing else
        pagePass(m, nullptr);
    } else {  // ZoneEdit
        const int gap = 16;
        add(ID_ZONE_CANVAS, {0, 0, W_, H_}, "", 0, false, true);
        const int bh = G(68, 56), w = std::min(G(260, 200), (W_ - 48 - 2 * gap) / 3), tot = 3 * w + 2 * gap, x0 = (W_ - tot) / 2, y = H_ - G(28, 20) - bh;
        bool valid = zone_has_ && (zx1_ - zx0_) >= S(24) && (zy1_ - zy0_) >= S(24);
        add(ID_ZONE_CANCEL, {x0, y, w, bh}, "Cancel", fBody(), false, true);
        add(ID_ZONE_RESET, {x0 + w + gap, y, w, bh}, "Full frame", fBody(), false, true);
        add(ID_ZONE_SAVE, {x0 + 2 * (w + gap), y, w, bh}, "Save", fBody(), valid, valid);
    }
    for (const auto& wd : widgets_) buttons_.push_back({wd.id, wd.r});
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Settings / Experimental / Connections / Debug pages (design "combined", README section 4): flat page in the bg colour, header (X left, bold title, actions right,
// hairline), content at the side margin, footer band pinned to the bottom. pagePass() is run twice per render: without a canvas from build() (hit
// areas only) and with one from render() (static text + rules); the widgets are drawn afterwards on top.
// ---------------------------------------------------------------------------------------------------------------------------------------------
void Menu::pagePass(const Model& m, Canvas* c) {
    const Canvas& ms = meas();
    std::vector<Widget> added;
    auto add = [&](int id, Rect r, std::string label, int px, bool sel, bool en, int icon = ICON_NONE, int style = ST_BUTTON, int corners = 0, std::string l2 = "") {
        added.push_back({id, r, std::move(label), px, sel, en, icon, style, corners, std::move(l2)});
    };
    const bool settings = screen_ == Screen::Settings, experimental = screen_ == Screen::Experimental, debug = screen_ == Screen::Debug, connections = screen_ == Screen::Connections;
    const bool compact = H_ < 900;                                                  // the 720-line geometry (694x720 / 1280x720)
    const int mx = G(48, 24), cw = W_ - 2 * mx, hdr = G(84, 64), bh = 52, fc = fCap(), fl = fLabel(), fb = fBody();
    const Prefs& p = m.prefs;
    auto hline = [&](int x, int y, int w) { if (c) c->fillRoundRect({x, y, w, 1}, 0, P_->line); };
    auto textTop = [&](int x, int top, const std::string& s, int px, Color col, bool bold = false) { if (c) c->text(x, capY(top, px), s, px, col, bold); };

    // ---- header ----
    if (c) c->fillRoundRect({0, 0, W_, H_}, 0, P_->bg);
    add(settings ? ID_CLOSE : ID_BACK, {mx - 12, (hdr - bh) / 2, bh, bh}, "", 0, false, true, ICON_CLOSE, ST_XBTN);
    if (c) c->text(mx - 12 + bh + 16, hdr / 2, settings ? "Settings" : debug ? "Debug" : connections ? "Connections" : "Experimental", fb, P_->text, true);
    hline(0, hdr - 1, W_);
    if (settings) {   // right side: "Connections >", "Experimental >", then "Debug >" (rightmost)
        int right = W_ - mx;
        auto hdrBtn = [&](int id, const char* label) {
            const int w = 18 + ms.textWidth(label, fl) + 4 + 22 + 12;
            right -= w; add(id, {right, (hdr - bh) / 2, w, bh}, label, fl, false, true, ICON_NONE, ST_HEADER); right -= 8;
        };
        hdrBtn(ID_DEBUG, "Debug");
        hdrBtn(ID_EXPERIMENTAL, "Experimental");
        hdrBtn(ID_CONNECTIONS, "Connections");
    }
    int y = hdr;

    // A setting block: name -> full-width segmented control (equal segments) -> hint (wraps, never shortened)
    using Seg = std::tuple<int, std::string, bool, bool>;   // id, label, selected, enabled
    const int blk = debug ? G(28, 16) : G(24, 14), segT = 8, hintT = G(7, 6);
    auto segments = [&](int x, int top, int w, const std::vector<Seg>& segs) {
        const int n = (int)segs.size(), gap = 4, sw = (w - (n - 1) * gap) / n;
        for (int i = 0; i < n; ++i) {
            const int sx = x + i * (sw + gap), ww = i == n - 1 ? x + w - sx : sw;
            add(std::get<0>(segs[i]), {sx, top, ww, bh}, std::get<1>(segs[i]), fl, std::get<2>(segs[i]), std::get<3>(segs[i]), ICON_NONE, ST_SEGMENT, (i == 0 ? 1 : 0) | (i == n - 1 ? 2 : 0));
        }
    };
    auto hintLines = [&](int x, int top, int w, const std::string& hint) {   // returns the height used
        const auto ls = wrap(ms, hint, fl, w);
        for (size_t i = 0; i < ls.size(); ++i) textTop(x, top + (int)i * lh(fl), ls[i], fl, P_->dim);
        return (int)ls.size() * lh(fl);
    };
    auto block = [&](const std::string& name, const std::string& hint, const std::vector<Seg>& segs) {
        y += blk;
        textTop(mx, y, name, fb, P_->text); y += lh(fb) + segT;
        segments(mx, y, cw, segs); y += bh;
        if (!hint.empty()) { y += hintT; y += hintLines(mx, y, cw, hint); }
    };
    auto caption = [&](const std::string& t) { y += blk; textTop(mx, y, t, fc, P_->dim); y += lh(fc) + 8; };
    // A list row (chevron / toggle): name + hint at the left, `rightW` px reserved at the right; hairlines above (first row) and below.
    auto listRow = [&](bool first, const std::string& name, const std::string& hint, int rightW, bool enabled) {
        const int pad = G(12, 10), tw = cw - rightW - 16;
        if (first) hline(mx, y, cw);
        const int top = y + 1;
        const auto hl = wrap(ms, hint, fl, tw);
        const int textH = lh(fb) + (hl.empty() ? 0 : 4 + (int)hl.size() * lh(fl));
        const int h = std::max(62, textH + 2 * pad);
        const int ty = top + (h - textH) / 2;
        textTop(mx, ty, name, fb, enabled ? P_->text : P_->off);
        for (size_t i = 0; i < hl.size(); ++i) textTop(mx, ty + lh(fb) + 4 + (int)i * lh(fl), hl[i], fl, P_->dim);
        y = top + h; hline(mx, y, cw); y += 1;
        return Rect{mx, top, cw, h};
    };

    std::vector<std::string> footLeft; std::string footRight;
    if (settings) {
        // ---- status line: Android Auto badge + text, chips at the right ----
        const int slh = G(64, 58);
        {
            const int cy = y + slh / 2;
            const Color badge = m.phone ? P_->ok : P_->warn;
            if (c) {
                c->fillRoundRect({mx, cy - 16, 32, 32}, 16, badge);
                drawIcon(*c, m.phone ? ICON_CHECK : ICON_BANG, {mx + 5, cy - 11, 22, 22}, m.phone ? P_->okT : P_->warnT);
            }
            const std::string big = m.phone ? "Android Auto connected" : "Android Auto not connected";
            if (c) c->text(mx + 44, cy, big, fb, P_->text);
            struct Chip { bool ok; std::string t; };
            std::vector<Chip> chips = {{m.camera, m.camera ? "Camera" : "No camera"}, {true, "Vehicle"}, {!m.home_wifi.empty(), m.home_wifi.empty() ? "Home Wi-Fi off" : "Home Wi-Fi"}};
            const int cg = G(20, 14), leftEnd = mx + 44 + ms.textWidth(big, fb) + 24;
            while (!chips.empty()) {                       // the chips never run into the status text: on a narrow window the last ones are left out
                int tot = -cg; for (auto& ch : chips) tot += 18 + ms.textWidth(ch.t, fc) + cg;
                if (W_ - mx - tot >= leftEnd) break;
                chips.pop_back();
            }
            int x = W_ - mx; for (auto& ch : chips) x -= 18 + ms.textWidth(ch.t, fc) + cg; x += cg;
            for (auto& ch : chips) {
                if (c) { c->fillRoundRect({x, cy - 5, 10, 10}, 5, ch.ok ? P_->ok : P_->warn); c->text(x + 18, cy, ch.t, fc, P_->dim); }
                x += 18 + ms.textWidth(ch.t, fc) + cg;
            }
            y += slh; hline(mx, y - 1, cw);
        }
        const bool sl = p.start_last, ss = p.start_settings;
        auto on = [&](Mode md) { return !sl && !ss && p.start_mode == md; };
        block("Start on", "What the screen shows when the vehicle starts.", {{ID_START_AA, "Android", on(Mode::FullAA), true}, {ID_START_CAM, "Camera", on(Mode::FullCam), true},
            {ID_START_PIP, "Window", on(Mode::Pip), true}, {ID_START_SPLIT, "Split", on(Mode::Split), true}, {ID_START_LAST, "Last", sl, true}});
        block("Split: phone share", m.split_drag_enabled ? "How much of the screen the phone gets in Split. Drag the divider for any other size." : "How much of the screen the phone gets in Split.",
            {{ID_SPLIT_33, "1/3", std::fabs(p.split_ratio - 0.33) < 0.04, true}, {ID_SPLIT_50, "1/2", std::fabs(p.split_ratio - 0.5) < 0.04, true}, {ID_SPLIT_67, "2/3", std::fabs(p.split_ratio - 0.67) < 0.04, true}});
        block("GPS source", H_ >= 1000 ? "Position Android Auto navigates with. Applies at the next phone connection." : "",   // the short window has no room for the hints of the two self-explanatory rows
            {{ID_GPS_VEHICLE, "Vehicle", p.gps_source == 0, true}, {ID_GPS_PHONE, "Phone", p.gps_source == 1, true}});
        block("Appearance", H_ >= 1000 ? "Auto follows the vehicle's day and night mode." : "", {{ID_THEME_AUTO, "Auto", p.theme == 0, true}, {ID_THEME_DARK, "Dark", p.theme == 1, true}, {ID_THEME_LIGHT, "Light", p.theme == 2, true}});
        {   // chevron row: Camera safe zone -> the zone editor. With a zone set, a "Clear" button sits at the right end of the row.
            y += blk;
            const bool zone = !p.roi.full();
            const std::string val = !m.camera ? "No camera" : zone ? "Custom" : "Full frame";
            const int chev = G(28, 24), clearW = zone ? 16 + ms.textWidth("Clear", fl) + 32 : 0;
            const int rightW = ms.textWidth(val, fl) + 16 + chev + (zone ? clearW + 16 : 0);
            const Rect row = listRow(true, "Camera safe zone", "The part of the picture that always stays visible.", rightW, m.camera);
            add(ID_ZONE_EDIT, row, "", 0, false, m.camera, ICON_NONE, ST_ROW);
            int rx = W_ - mx;
            if (zone) { rx -= clearW; add(ID_ZONE_RESET, {rx, row.y + (row.h - bh) / 2, clearW, bh}, "Clear", fl, false, true, ICON_NONE, ST_BUTTON); rx -= 16; }
            if (c) {
                drawIcon(*c, ICON_CHEV, {rx - chev, row.y + (row.h - chev) / 2, chev, chev}, P_->dim);
                const int vw = ms.textWidth(val, fl); c->text(rx - chev - 16 - vw, row.y + row.h / 2, val, fl, P_->dim);
            }
        }
        footLeft = {"Changes apply right away.", ""};
        footRight = m.build;
    } else if (experimental) {
        block("HD calling", "Wideband (mSBC) call audio. Probe only logs. Applies at the next connection.",
            {{ID_EXP_HD_OFF, "Off", p.exp_hd_calling == 0, true}, {ID_EXP_HD_PROBE, "Probe", p.exp_hd_calling == 1, true}, {ID_EXP_HD_ON, "On", p.exp_hd_calling == 2, true}});
        y += blk;
        struct T { const char* name; const char* hint; bool on; int idOff, idOn; } ts[] = {
            {"Hardware video decode", "Less CPU at 1080p. Applies after Restart bridge in Debug.", p.exp_hw_decode, ID_EXP_HWDEC_OFF, ID_EXP_HWDEC_ON},
            {"Home Wi-Fi link while driving", "Keeps the home network link while moving (shares the phone's radio). Off: parked only.", p.exp_home_wifi, ID_EXP_HOMEWIFI_OFF, ID_EXP_HOMEWIFI_ON},
            {"Split divider drag", "Drag the line between the panes.", p.split_drag, ID_DBG_SPLITDRAG_OFF, ID_DBG_SPLITDRAG_ON},
            {"Full-width camera in Split", "The camera fills its half of Split instead of showing bars.", p.exp_split_cover, ID_EXP_SPLITCOVER_OFF, ID_EXP_SPLITCOVER_ON},
            {"Bar wakes from the top only", "Tap the top center of the screen for the control bar. Other taps go to Android Auto only.", p.exp_wake_zone, ID_EXP_WAKEZONE_OFF, ID_EXP_WAKEZONE_ON}};
        bool first = true;
        for (const auto& t : ts) {   // the whole row is the hit target; a tap asks for the opposite state
            const Rect row = listRow(first, t.name, t.hint, 64, true); first = false;
            add(t.on ? t.idOff : t.idOn, row, "", 0, t.on, true, ICON_NONE, ST_TOGGLE);
        }
        footLeft = {"Experiments can be switched off here at any time.", "Experiments can be switched off any time.", ""};
        footRight = m.software_line.empty() ? m.build : m.software_line;
    } else if (connections) {   // Connections: fixed height, no scrolling. Bluetooth (phone radio, bonded phones, vehicle) | Wi-Fi | Recovery always visible
        // Everything is measured first. On a short window hints are left out, least useful first (the refusal advice last), and any that fit again
        // afterwards are put back, most useful first; only if that is not enough are fewer phone rows shown ("and N more"). Nothing is shortened or scrolled.
        const int pad = G(12, 10), rh = G(68, 56), moreH = lh(fl) + 8, limit = H_ - G(56, 48) - G(16, 8);
        const int forgetW = 32 + std::max(ms.textWidth("Forget", fl, true), ms.textWidth("Tap again", fl, true)), dotW = 10;
        struct Row { std::string name, hint; int rightW; bool enabled; int prio; bool hide = false; std::string tag; };   // tag: short status shown at the right when the hint is left out   // prio: lower = left out first
        auto rowH = [&](const Row& r) {                                // the same sums as listRow()
            const auto hl = r.hide ? std::vector<std::string>() : wrap(ms, r.hint, fl, cw - r.rightW - 16);
            const int textH = lh(fb) + (hl.empty() ? 0 : 4 + (int)hl.size() * lh(fl));
            return std::max(62, textH + 2 * pad) + 2;
        };
        Row radio{m.bt_phone_radio.empty() ? std::string("Phone radio") : m.bt_phone_radio, "Phones pair with this name. Visible for pairing.", 0, true, 1};
        std::vector<Row> phones;
        for (const auto& d : m.bt_phones) {
            const bool refused = d.refused >= 3 && !d.connected;
            phones.push_back({d.name.empty() ? d.addr : d.name, d.connected ? std::string("Connected") : refused
                ? "Refusing the bridge (" + std::to_string(d.refused) + " times). Forget it here and on the phone, then pair again." : std::string("Paired, not connected"),
                forgetW, true, refused ? 5 : 3, false, d.connected ? "Connected" : refused ? "Refusing" : "Not connected"});
        }
        const std::string vr = m.bt_vehicle_radio;
        Row vehicle{vr.empty() ? std::string("Vehicle") : "Vehicle (pairs with \"" + vr + "\")",
            m.bt_vehicle_paired == 1 ? (m.bt_vehicle_name.empty() ? std::string("Paired") : m.bt_vehicle_name) + (m.bt_vehicle_connected ? ", connected" : ", not connected")
            : m.bt_vehicle_paired == 0 ? "Not paired. In the vehicle's Bluetooth menu, pair \"" + vr + "\". Needed for calls." : std::string("No vehicle radio found."), dotW + 8, true, 4, false, m.bt_vehicle_paired == 1 ? (m.bt_vehicle_connected ? "Connected" : "Not connected") : m.bt_vehicle_paired == 0 ? "Not paired" : "No radio"};
        Row home{"Home network", m.home_wifi.empty() ? "Not connected. The bridge joins it while parked at home." : "Connected", 0, true, 2, false, m.home_wifi.empty() ? "Not connected" : "Connected"};
        Row more{"More networks", "Coming in a later update.", 0, false, 0, false, "Later update"};
        int shown = std::min(3, (int)phones.size());
        for (;;) {
            std::vector<Row*> rows = {&radio, &vehicle, &home, &more};
            for (int i = 0; i < shown; ++i) rows.push_back(&phones[i]);
            std::stable_sort(rows.begin(), rows.end(), [](const Row* a, const Row* b) { return a->prio < b->prio; });
            auto total = [&] {
                int h = y + 3 * (blk + lh(fc) + 8) + rowH(radio) + rowH(vehicle) + rowH(home) + rowH(more) + rh + ((int)phones.size() > shown ? moreH : 0);
                for (int i = 0; i < shown; ++i) h += rowH(phones[i]);
                return h;
            };
            for (Row* r : rows) r->hide = false;
            for (Row* r : rows) { if (total() <= limit) break; r->hide = true; }
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) if ((*it)->hide) { (*it)->hide = false; if (total() > limit) (*it)->hide = true; }
            if (total() <= limit || shown <= 1) break;
            --shown;
        }
        auto row = [&](bool first, const Row& r) {
            const bool tagged = r.hide && !r.tag.empty();
            const int tw = tagged ? ms.textWidth(r.tag, fl) : 0, right = r.rightW + (tagged ? tw + (r.rightW ? 16 : 0) : 0);
            const Rect rr = listRow(first, r.name, r.hide ? std::string() : r.hint, right, r.enabled);
            if (tagged && c) c->text(W_ - mx - r.rightW - (r.rightW ? 16 : 0) - tw, rr.y + rr.h / 2, r.tag, fl, P_->dim);   // same look as Settings' row values ("Full frame")
            return rr;
        };
        caption("Bluetooth");
        row(true, radio);
        for (int i = 0; i < shown; ++i) {
            const Rect rr = row(false, phones[i]);
            const int id = ID_BT_FORGET0 + i;
            add(id, {W_ - mx - forgetW, rr.y + (rr.h - bh) / 2, forgetW, bh}, "Forget", fl, armed(id), true, ICON_NONE, ST_DANGER_SM);
        }
        bool vfirst = false;
        if ((int)phones.size() > shown) {
            textTop(mx, y + 4, "and " + std::to_string((int)phones.size() - shown) + " more", fl, P_->dim);
            y += moreH; vfirst = true;
        }
        {
            const Rect vrr = row(vfirst, vehicle);
            const bool ok = m.bt_vehicle_paired == 1 && m.bt_vehicle_connected;
            if (c) c->fillRoundRect({W_ - mx - dotW, vrr.y + vrr.h / 2 - 5, dotW, dotW}, 5, ok ? P_->ok : P_->warn);
        }
        caption("Wi-Fi");
        row(true, home);
        row(false, more);
        caption("Recovery, tap twice");
        add(ID_BT_RESET, {mx, y, cw, rh}, "Reset Bluetooth", fl, armed(ID_BT_RESET), true, ICON_NONE, ST_DANGER, 0, "Forget all phones. The vehicle stays paired.");
        y += rh;
        footLeft = {"Forget a phone here and on the phone before pairing again.", "Forget on both sides before re-pairing.", ""};
        footRight = m.software_line.empty() ? m.build : m.software_line;
    } else {   // Debug: fixed height, no scrolling; RECOVERY always visible
#ifdef AA_BRIDGE_DEBUG_SENSORS
        caption("Test values sent to the phone");
#else
        caption("Display override");
#endif
        auto override_ = [&](const std::string& name, const std::string& hint, const std::vector<Seg>& segs, bool firstRow) {
            if (compact) {   // one line: 150 px name column, segmented control fills the rest; no hint
                if (!firstRow) y += 8;
                const auto nl = wrap(ms, name, fb, 150);
                for (size_t i = 0; i < nl.size(); ++i) if (c) c->text(mx, y + bh / 2 + (int)((i - (nl.size() - 1) / 2.0) * fb * 1.1), nl[i], fb, P_->text);
                segments(mx + 162, y, cw - 162, segs); y += bh;
            } else {
                if (!firstRow) y += blk;
                textTop(mx, y, name, fb, P_->text); y += lh(fb) + segT;
                segments(mx, y, cw, segs); y += bh;
                if (!hint.empty()) { y += hintT; y += hintLines(mx, y, cw, hint); }
            }
        };
#ifdef AA_BRIDGE_DEBUG_SENSORS   // bench/test builds only: simulated vehicle sensor values (compiled out of release builds)
        override_("Gear", "", {{ID_DBG_GEAR_T, "Vehicle", p.dbg_gear == 0, true}, {ID_DBG_GEAR_P, "Park", p.dbg_gear == 1, true}, {ID_DBG_GEAR_R, "Reverse", p.dbg_gear == 2, true}, {ID_DBG_GEAR_D, "Drive", p.dbg_gear == 3, true}}, true);
        override_("Driving status", "Bench test: simulated speed, gear and brake values.", {{ID_DBG_DRV_T, "Vehicle", p.dbg_driving == 0, true}, {ID_DBG_DRV_PARKED, "Parked", p.dbg_driving == 1, true}, {ID_DBG_DRV_MOVING, "Moving", p.dbg_driving == 2, true}}, false);
        const bool nightFirst = false;
#else
        const bool nightFirst = true;
#endif
        override_("Night mode", "", {{ID_DBG_NIGHT_T, "Vehicle", p.dbg_night == 0, true}, {ID_DBG_NIGHT_DAY, "Day", p.dbg_night == 1, true}, {ID_DBG_NIGHT_NIGHT, "Night", p.dbg_night == 2, true}}, nightFirst);
        caption("Software");
        {   // live update line + hint; while downloading, a progress bar at the right of the row
            const std::string lbl = m.update_line.empty() ? "Up to date" : m.update_line;
            const std::string hint = m.update_line.empty() && m.update_hint.empty() ? "Not checked yet" : m.update_hint;
            int pct = -1;
            if (m.update_line.rfind("Downloading", 0) == 0) { const char* d = m.update_line.c_str() + 11; while (*d == ' ') ++d; if (*d >= '0' && *d <= '9') pct = std::clamp(std::atoi(d), 0, 100); }
            const int barW = pct >= 0 ? std::min(G(300, 200), cw / 3) : 0, tw = cw - (barW ? barW + 24 : 0);
            const auto ll = wrap(ms, lbl, fb, tw);
            for (size_t i = 0; i < ll.size(); ++i) textTop(mx, y + (int)i * lh(fb), ll[i], fb, P_->text);
            const int top = y; y += (int)ll.size() * lh(fb);
            if (!hint.empty()) { y += compact ? 2 : 4; y += hintLines(mx, y, tw, hint); }
            if (barW && c) {
                const Rect tr{W_ - mx - barW, top + (y - top) / 2 - 5, barW, 10};
                c->fillRoundRect(tr, 5, P_->track);
                if (pct > 0) c->fillRoundRect({tr.x, tr.y, std::max(10, barW * pct / 100), 10}, 5, P_->acc);
            }
        }
        caption("Vehicle reports");
        {   // 3-column key/value grid in a card. 1080: key above value. 720: key and value on one line.
            const int padY = compact ? 10 : 14, padX = compact ? 16 : 20, rg = compact ? 6 : 10, colG = 16, colW = (cw - 2 * padX - 2 * colG) / 3;
            const int n = (int)m.vehicle_kv.size(), rows = n ? (n + 2) / 3 : 1, cellH = compact ? lh(fl) : lh(fc) + lh(fl);
            const Rect box{mx, y, cw, 2 * padY + rows * cellH + (rows - 1) * rg};
            if (c) {
                c->fillRoundRect(box, 8, P_->surf);
                if (!n) textTop(box.x + padX, box.y + padY, "No vehicle data yet", fl, P_->dim);
                for (int i = 0; i < n; ++i) {
                    const int cx = box.x + padX + (i % 3) * (colW + colG), cy = box.y + padY + (i / 3) * (cellH + rg);
                    const auto& kv = m.vehicle_kv[i];
                    if (compact) {   // shared baseline
                        const int base = cy + (int)std::lround(fl * 0.93);
                        c->text(cx, capB(base, fc), kv.first, fc, P_->dim);
                        c->text(cx + ms.textWidth(kv.first, fc) + 8, capB(base, fl), kv.second, fl, P_->text);
                    } else {
                        textTop(cx, cy, kv.first, fc, P_->dim);
                        textTop(cx, cy + lh(fc), kv.second, fl, P_->text);
                    }
                }
            }
            y = box.y + box.h;
        }
        caption("Recovery, tap twice");
        {   // equal buttons; the first tap turns the SAME rectangle red ("Tap again to confirm" + a 3 s countdown line), nothing moves or resizes
            struct R { int id; std::string l1, l2; };
            std::vector<R> rs;
            if (!m.update_staged.empty()) rs.push_back({ID_DBG_APPLY_UPDATE, "Restart into", m.update_staged});
            rs.push_back({ID_DBG_RESTART, "Restart bridge", "Video and phone link"});
            rs.push_back({ID_DBG_REBOOT, "Reboot Pi", "Whole adapter"});
            const int n = (int)rs.size(), gap = 8, rh = G(68, 56), w = (cw - (n - 1) * gap) / n;
            for (int i = 0; i < n; ++i) {
                const int x = mx + i * (w + gap), ww = i == n - 1 ? mx + cw - x : w;
                add(rs[i].id, {x, y, ww, rh}, rs[i].l1, fl, armed(rs[i].id), true, ICON_NONE, ST_DANGER, 0, rs[i].l2);
            }
            y += rh;
        }
        footLeft = {"Android Auto returns by itself.", ""};
        footRight = m.software_line.empty() ? m.build : m.software_line;
    }
    if (c) drawFooter(*c, footLeft, footRight);
    if (!c) for (auto& w : added) widgets_.push_back(std::move(w));
    else page_bottom_ = y;
}

void Menu::drawFooter(Canvas& c, const std::vector<std::string>& left, const std::string& right) {
    const int mx = G(48, 24), fh = G(56, 48), cy = H_ - fh / 2, fc = fCap();
    c.fillRoundRect({mx, H_ - fh, W_ - 2 * mx, 1}, 0, P_->line);
    const int rw = right.empty() ? 0 : c.textWidth(right, fc);
    if (rw) c.text(W_ - mx - rw, cy, right, fc, P_->dim);
    for (const auto& l : left) {                                     // first candidate that fits left of the tag (24 px clear); never shortened with "..."
        if (c.textWidth(l, fc) <= W_ - 2 * mx - rw - (rw ? 24 : 0)) { if (!l.empty()) c.text(mx, cy, l, fc, P_->dim); break; }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------------------------------------------------------
// Icons are drawn into a square box: Material masks fill the box (their 24 px grid carries its own padding), hand-drawn ones use fractions of it.
void Menu::drawIcon(Canvas& c, int icon, const Rect& area, Color fg, double alpha) {
    const int u = std::min(area.w, area.h);
    const double ox = area.x + (area.w - u) / 2.0, oy = area.y + (area.h - u) / 2.0;
    auto X = [&](double f) { return ox + f * u; };
    auto Y = [&](double f) { return oy + f * u; };
    auto R = [&](double fx, double fy, double fw, double fh) { return Rect{(int)std::lround(X(fx)), (int)std::lround(Y(fy)), std::max(1, (int)std::lround(fw * u)), std::max(1, (int)std::lround(fh * u))}; };
    const Color col = fg.withAlpha(alpha);
    {   // the icon set (Material Design Icons, alpha masks): everything but the Android Auto mark, the bolt and the small glyphs
        const char* nm = icon == ICON_CAM ? "videocam" : icon == ICON_PIP ? "picture_in_picture_alt" : icon == ICON_SPLIT ? "splitscreen" : icon == ICON_GEAR ? "settings"
            : icon == ICON_MAX ? "fullscreen" : icon == ICON_CLOSE ? "close" : icon == ICON_FIT ? "fit_screen" : icon == ICON_FILL ? "zoom_out_map" : icon == ICON_MIRROR ? "flip"
            : icon == ICON_FLIP ? "flip_vertical" : icon == ICON_RESET ? "settings_backup_restore" : icon == ICON_ZONE ? "crop" : icon == ICON_PRECOND ? "battery_charging_full" : nullptr;
        if (const IconMask* mk = nm ? iconMask(nm) : nullptr) {
            c.drawMask(mk->a, mk->w, mk->h, {(int)std::lround(ox), (int)std::lround(oy), u, u}, col);
            return;
        }
    }
    switch (icon) {
    case ICON_AA:      // navigation arrow (the Android Auto mark)
        c.fillTriangle(X(0.5), Y(0.14), X(0.18), Y(0.84), X(0.5), Y(0.68), col);
        c.fillTriangle(X(0.5), Y(0.14), X(0.82), Y(0.84), X(0.5), Y(0.68), col.withAlpha(alpha * 0.72));
        break;
    case ICON_ENERGY: {    // lightning bolt (Material "bolt" shape, hand-drawn: not in the icon set)
        c.fillTriangle(X(0.56), Y(0.10), X(0.30), Y(0.56), X(0.50), Y(0.56), col);
        c.fillTriangle(X(0.44), Y(0.90), X(0.70), Y(0.44), X(0.50), Y(0.44), col);
        c.fillTriangle(X(0.30), Y(0.56), X(0.50), Y(0.56), X(0.52), Y(0.44), col);
        c.fillTriangle(X(0.48), Y(0.56), X(0.70), Y(0.44), X(0.50), Y(0.44), col);
        break; }
    case ICON_CHEV:    // ">" (header buttons, list rows)
        c.line(X(0.42), Y(0.30), X(0.60), Y(0.50), std::max(2.0, u * 0.09), col);
        c.line(X(0.60), Y(0.50), X(0.42), Y(0.70), std::max(2.0, u * 0.09), col);
        break;
    case ICON_CHECK:
        c.line(X(0.20), Y(0.52), X(0.40), Y(0.72), std::max(2.0, u * 0.11), col);
        c.line(X(0.40), Y(0.72), X(0.80), Y(0.30), std::max(2.0, u * 0.11), col);
        break;
    case ICON_BANG:
        c.line(X(0.5), Y(0.20), X(0.5), Y(0.56), std::max(2.0, u * 0.13), col);
        c.fillRoundRect(R(0.43, 0.70, 0.14, 0.14), u * 0.07, col);
        break;
    default: break;
    }
}

void Menu::drawWidget(Canvas& c, const Widget& w) {
    if (w.id == ID_NONE || w.id == ID_ZONE_CANVAS) return;                    // invisible touch absorbers
    const Color white{255, 255, 255, 255};
    if (w.id == ID_SPLIT_HANDLE) {                                            // the divider grip: a short bar on the pane boundary (the hit band is much taller)
        const int gw = S(96), gh = S(8), cy = w.r.y + w.r.h / 2;
        c.fillRoundRect({(w.r.x + w.r.w - gw) / 2 - S(6), cy - gh / 2 - S(6), gw + S(12), gh + S(12)}, S(10), P_->paneBtn);
        c.fillRoundRect({(w.r.x + w.r.w - gw) / 2, cy - gh / 2, gw, gh}, gh / 2, w.selected ? P_->acc : white.withAlpha(0.85));
        return;
    }
    const bool pressed = pressed_ == w.id;
    switch (w.style) {
    case ST_TILE: {    // control bar tile: rest = no fill; selected mode = blue; Precondition on = amber
        const bool warm = w.id == ID_PRECOND && w.selected;
        const Color bg = warm ? P_->warn : w.selected ? P_->acc : pressed ? P_->surf2 : Color{0, 0, 0, 0};
        if (bg.a) c.fillRoundRect(w.r, 10, bg);
        const Color fg = warm ? P_->warnT : w.selected ? white : P_->tileIc;
        drawIcon(c, w.icon, {w.r.x + (w.r.w - 28) / 2, w.r.y + (w.r.h - 28) / 2, 28, 28}, fg, 1.0);
        break; }
    case ST_PANE: {    // PiP Max / Close
        c.fillRoundRect(w.r, 10, pressed ? P_->acc : P_->paneBtn);
        drawIcon(c, w.icon, {w.r.x + (w.r.w - 28) / 2, w.r.y + (w.r.h - 28) / 2, 28, 28}, white, 1.0);
        break; }
    case ST_CHIP: {    // full-screen camera bar
        const Color bg = w.selected ? P_->acc : pressed ? P_->surf2 : P_->barBg;
        const Color fg = w.selected ? white : w.enabled ? P_->text : P_->off;
        c.fillRoundRect(w.r, 12, bg);
        if (!w.selected) c.strokeRoundRect(w.r, 12, 1, P_->line2);
        const int ic = 28, gap = 6, tot = ic + gap + lh(w.px), top = w.r.y + (w.r.h - tot) / 2;
        drawIcon(c, w.icon, {w.r.x + (w.r.w - ic) / 2, top, ic, ic}, fg, 1.0);
        c.textCentered({w.r.x, top + ic + gap, w.r.w, lh(w.px)}, w.label, w.px, fg);
        break; }
    case ST_SEGMENT: {
        const Color bg = w.selected ? P_->acc : pressed ? P_->track : P_->surf2;
        const double ro = 6, ri = 4, l = (w.corners & 1) ? ro : ri, r = (w.corners & 2) ? ro : ri;
        c.fillRoundRect4(w.r, l, r, r, l, bg);
        c.textCentered(w.r, w.label, w.px, w.selected ? white : w.enabled ? P_->text : P_->off, w.selected);
        break; }
    case ST_HEADER: {  // "Experimental >" / "Debug >"
        c.fillRoundRect(w.r, 6, pressed ? P_->track : P_->surf2);
        c.text(w.r.x + 18, w.r.y + w.r.h / 2, w.label, w.px, P_->text);
        drawIcon(c, ICON_CHEV, {w.r.x + w.r.w - 12 - 22, w.r.y + (w.r.h - 22) / 2, 22, 22}, P_->dim);
        break; }
    case ST_XBTN: {
        c.fillRoundRect(w.r, 6, pressed ? P_->track : P_->surf2);
        const int ic = G(28, 24);
        drawIcon(c, ICON_CLOSE, {w.r.x + (w.r.w - ic) / 2, w.r.y + (w.r.h - ic) / 2, ic, ic}, P_->text);
        break; }
    case ST_ROW:       // chevron row: text drawn by the page; only press feedback here
        if (pressed) c.fillRoundRect(w.r, 0, P_->surf2.withAlpha(0.5));
        break;
    case ST_TOGGLE: {  // 64x36 switch at the right end of the row
        const Rect t{w.r.x + w.r.w - 64, w.r.y + (w.r.h - 36) / 2, 64, 36};
        if (w.selected) c.fillRoundRect(t, 18, P_->acc);
        else { c.fillRoundRect(t, 18, P_->surf2); c.strokeRoundRect(t, 18, 1, P_->line2); }
        c.fillRoundRect({t.x + (w.selected ? 32 : 4), t.y + 4, 28, 28}, 14, w.selected ? white : P_->tileIc);
        break; }
    case ST_DANGER: {  // recovery: at rest dark red with two lines; armed: the same rect solid red, "Tap again to confirm" + countdown line
        const bool arm = w.selected;
        c.fillRoundRect(w.r, 6, arm ? P_->danger : P_->dangerBg);
        const int fc = fCap(), tot = lh(w.px) + lh(fc), top = w.r.y + (w.r.h - tot) / 2;
        c.textCentered({w.r.x, top, w.r.w, lh(w.px)}, arm ? std::string("Tap again to confirm") : w.label, w.px, arm ? white : P_->dangerFg, true);
        c.textCentered({w.r.x, top + lh(w.px), w.r.w, lh(fc)}, arm ? w.label : w.label2, fc, arm ? P_->armedFg2 : P_->dangerFg2);
        if (arm) {
            const double left = std::clamp((3000.0 - (now_ - arm_t_)) / 3000.0, 0.0, 1.0);
            const int bw = (int)std::lround(w.r.w * left);
            if (bw > 0) c.fillRoundRect4({w.r.x, w.r.y + w.r.h - 4, bw, 4}, 0, bw >= w.r.w - 2 ? 0 : 2, 2, 2, white.withAlpha(0.85));
        }
        break; }
    case ST_DANGER_SM: {   // "Forget" in a list row: the same two-tap rule in one line; armed = the same rect solid red, "Tap again" + countdown line
        const bool arm = w.selected;
        c.fillRoundRect(w.r, 6, arm ? P_->danger : P_->dangerBg);
        c.textCentered(w.r, arm ? std::string("Tap again") : w.label, w.px, arm ? white : P_->dangerFg, true);
        if (arm) {
            const double left = std::clamp((3000.0 - (now_ - arm_t_)) / 3000.0, 0.0, 1.0);
            const int bw = (int)std::lround(w.r.w * left);
            if (bw > 0) c.fillRoundRect4({w.r.x, w.r.y + w.r.h - 4, bw, 4}, 0, bw >= w.r.w - 2 ? 0 : 2, 2, 2, white.withAlpha(0.85));
        }
        break; }
    default: {         // plain button (Clear, zone editor buttons)
        const Color bg = !w.enabled ? P_->surf2.withAlpha(0.6) : w.selected ? P_->acc : (pressed ? P_->track : P_->surf2);
        const Color fg = !w.enabled ? P_->off : w.selected ? white : P_->text;
        c.fillRoundRect(w.r, 6, bg);
        if (w.icon != ICON_NONE) drawIcon(c, w.icon, {w.r.x + w.r.w / 5, w.r.y + w.r.h / 5, w.r.w * 3 / 5, w.r.h * 3 / 5}, fg, 1.0);
        else c.textCentered(w.r, w.label, w.px, fg, w.selected);
    } }
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Energy page (Mode::Energy): opaque, device-owned. Design "combined" (ford-native layout): header, hero line (battery %), battery bar, two cards,
// a details list in priority order (as many rows as fit above the footer), footer. Everything comes from the Model's energy_* fields; values the
// Model does not carry (range, time to target, trip efficiency) are left out rather than invented.
// ---------------------------------------------------------------------------------------------------------------------------------------------
namespace {
struct Tok { std::string s; bool num; };
// "+12.3 kW" -> [+12.3 (num), kW], "62% to 90%" -> [62, %, to, 90, %], "regen" -> [regen (num)]
std::vector<Tok> tokens(const std::string& v) {
    std::vector<Tok> out; size_t i = 0;
    while (i < v.size()) {
        while (i < v.size() && v[i] == ' ') ++i;
        if (i >= v.size()) break;
        size_t j = v.find(' ', i); if (j == std::string::npos) j = v.size();
        const std::string w = v.substr(i, j - i);
        size_t k = 0; while (k < w.size() && (std::isdigit((unsigned char)w[k]) || w[k] == '.' || w[k] == '+' || w[k] == '-')) ++k;
        if (k == 0) out.push_back({w, out.empty()});                     // a leading word ("regen", a dash) is the readout itself
        else { out.push_back({w.substr(0, k), true}); if (k < w.size()) out.push_back({w.substr(k), false}); }
        i = j;
    }
    return out;
}
bool parseNum(const std::string& s, double& v) { char* e = nullptr; const char* b = s.c_str(); while (*b == ' ' || *b == '+') ++b; v = std::strtod(b, &e); return e && e != b; }
}  // namespace

void Menu::drawEnergyPage(Canvas& c, const Model& m) {
    const int mx = G(48, 24), cw = W_ - 2 * mx, hdr = G(84, 64), fc = fCap(), fl = fLabel(), fb = fBody(), fr = fRead();
    c.fillRoundRect({0, 0, W_, H_}, 0, P_->bg);
    const bool charging = m.energy_big_a_label == "Charging" || m.energy_big_a_label == "Charger";   // UiController's plugged-in view
    // pull the hero / bar values out of the rows
    const Model::EnergyRow* batt = nullptr; const Model::EnergyRow* kwh = nullptr; const Model::EnergyRow* range = nullptr; const Model::EnergyRow* drawing = nullptr;
    std::vector<const Model::EnergyRow*> rows;
    for (const auto& r : m.energy_rows) {
        if (r.label == "Battery" && !batt) batt = &r;
        else if (r.label == "Energy remaining" && !kwh) kwh = &r;
        else if (r.label == "Range" && !range) range = &r;
        else if (r.label == "Drawing" && charging && !drawing) drawing = &r;   // shown as the Charging card's sub-line instead
        else rows.push_back(&r);
    }
    double soc = -1, target = -1;
    if (charging) {   // energy_big_b: "62%" or "62% to 90%"
        double v; if (parseNum(m.energy_big_b, v)) soc = v;
        const size_t to = m.energy_big_b.find(" to "); if (to != std::string::npos && parseNum(m.energy_big_b.substr(to + 4), v)) target = v;
    } else if (batt && batt->level >= 0) { double v; if (parseNum(batt->value, v)) soc = v; }

    // ---- header ----
    const int ico = G(28, 24);
    drawIcon(c, ICON_ENERGY, {mx, (hdr - ico) / 2, ico, ico}, P_->dim);
    c.text(mx + ico + 8, hdr / 2, "Energy", fb, P_->text, true);
    {
        const std::string st = charging ? "Plugged in" : m.moving ? "Driving" : "Parked";
        const int tw = c.textWidth(st, fc);
        c.text(W_ - mx - tw, hdr / 2, st, fc, P_->dim);
        c.fillRoundRect({W_ - mx - tw - 18, hdr / 2 - 5, 10, 10}, 5, P_->ok);
    }
    c.fillRoundRect({0, hdr - 1, W_, 1}, 0, P_->line);
    // ---- hero line: "71 %  208 mi" + state at the right ----
    int y = hdr + 18;
    {
        const int base = y + (int)std::lround(fr * 0.805);              // baseline of a line-height:1 readout box
        int x = mx;
        auto part = [&](const std::string& num, const std::string& unit) {
            c.text(x, capB(base, fr), num, fr, P_->text); x += c.textWidth(num, fr) + 6;
            c.text(x, capB(base, fb), unit, fb, P_->dim); x += c.textWidth(unit, fb) + 28;
        };
        if (soc >= 0) part(std::to_string((int)std::lround(soc)), "%"); else part("\xe2\x80\x94", "%");
        if (range && range->level >= 0) part(range->value, range->unit.empty() ? "mi" : range->unit);
        std::string lab, val;
        double kw = 0; const bool haveKw = parseNum(m.energy_big_a, kw);
        if (charging) { if (haveKw) { lab = m.energy_big_a_label + ": "; val = m.energy_big_a; } }
        else if (haveKw && !m.energy_big_a.empty() && m.energy_big_a[0] == '+') { lab = "Regenerating: "; val = m.energy_big_a.substr(1); }
        else if (haveKw && kw > 0.05) { lab = "Using: "; val = m.energy_big_a; }
        if (!val.empty()) {
            const int vw = c.textWidth(val, fl, true), lw = c.textWidth(lab, fl);
            if (W_ - mx - vw - lw >= x) {                                // never over the readout
                c.text(W_ - mx - vw - lw, capB(base, fl), lab, fl, P_->dim);
                c.text(W_ - mx - vw, capB(base, fl), val, fl, P_->accT, true);
            }
        }
        y += fr + 14;
        c.fillRoundRect({mx, y, cw, 1}, 0, P_->line); y += 1;
    }
    // ---- battery bar ----
    {
        y += 20;
        const int cy = capY(y, fl);
        if (charging && target >= 0) {
            const std::string a = "Target charge: ", b = std::to_string((int)std::lround(target)) + "%";
            c.text(mx, cy, a, fl, P_->dim); c.text(mx + c.textWidth(a, fl), cy, b, fl, P_->text);
        } else c.text(mx, cy, charging ? "Battery" : "Battery", fl, P_->dim);
        if (kwh && kwh->level >= 0) {
            const std::string a = kwh->value + " " + kwh->unit, b = " remaining";
            const int bw = c.textWidth(b, fl), aw = c.textWidth(a, fl);
            c.text(W_ - mx - bw, cy, b, fl, P_->dim); c.text(W_ - mx - bw - aw, cy, a, fl, P_->text);
        }
        y += lh(fl) + 12;
        const Rect tr{mx, y, cw, 14};
        c.fillRoundRect(tr, 7, P_->track);
        const int fx = soc >= 0 ? (int)std::lround(cw * std::clamp(soc, 0.0, 100.0) / 100.0) : 0;
        if (charging && target > soc && soc >= 0) {
            const int tx = (int)std::lround(cw * std::clamp(target, 0.0, 100.0) / 100.0);
            c.fillRoundRect4({mx + fx - 7, y, tx - fx + 7, 14}, 0, 7, 7, 0, P_->tgt);
        }
        if (fx > 0) c.fillRoundRect({mx, y, std::max(14, fx), 14}, 7, P_->bat);
        if (charging && target >= 0) {
            const int kx = mx + (int)std::lround(cw * std::clamp(target, 0.0, 100.0) / 100.0);
            c.fillRoundRect({kx - 19, y + 7 - 19, 38, 38}, 19, P_->bg);      // 5 px ring in the page colour
            c.fillRoundRect({kx - 14, y + 7 - 14, 28, 28}, 14, P_->text);
        }
        y += 14;
    }
    // ---- two cards ----
    {
        y += 24;
        const int gap = G(12, 8), w = (cw - gap) / 2, pt = 16, px = 22, pb = 18;
        struct Card { std::string title, value, sub; bool accent, meter; };
        Card a, b;
        if (charging) {
            a = {m.energy_big_a_label, m.energy_big_a, drawing && drawing->level >= 0 ? drawing->value : "", true, false};
            if (size_t k = a.sub.find(" @ "); k != std::string::npos) a.sub.replace(k, 3, " at ");
            b = {m.energy_big_b_label, m.energy_big_b, "", false, false};
        } else {
            a = {m.energy_big_a_label.empty() ? "Power" : m.energy_big_a_label, m.energy_big_a, "", true, true};
            double v; const bool numeric = parseNum(m.energy_big_b, v);
            b = {"Efficiency, last 30 s", numeric ? m.energy_big_b + " mi/kWh" : m.energy_big_b, "", false, false};
        }
        auto body = [&](const Card& k) { return lh(fl) + 14 + fr + (k.meter ? 18 + 10 + 8 + lh(fc) : 0) + (k.sub.empty() ? 0 : 14 + lh(fl)); };
        const int ch = pt + std::max(body(a), body(b)) + pb;
        auto draw = [&](int x, const Card& k) {
            c.fillRoundRect({x, y, w, ch}, 8, P_->surf);
            int yy = y + pt;
            c.text(x + px, capY(yy, fl), k.title, fl, P_->dim); yy += lh(fl) + 14;
            const int base = yy + (int)std::lround(fr * 0.805);
            int xx = x + px;
            for (const auto& t : tokens(k.value)) {
                if (t.num) { c.text(xx, capB(base, fr), t.s, fr, k.accent ? P_->accT : P_->text); xx += c.textWidth(t.s, fr) + 8; }
                else { c.text(xx, capB(base, fb), t.s, fb, P_->dim); xx += c.textWidth(t.s, fb) + 14; }
            }
            yy += fr;
            if (k.meter) {   // regen (left) / use (right) around a centre tick; fill from the value to the centre. Full scale: 100 kW each way.
                yy += 18;
                const Rect mr{x + px, yy, w - 2 * px, 10}; const int mid = mr.x + mr.w / 2;
                c.fillRoundRect(mr, 5, P_->track);
                double kw = 0;
                if (parseNum(k.value, kw)) {
                    if (!k.value.empty() && k.value[0] == '+') kw = -kw;            // "+" = regen into the pack
                    const int len = (int)std::lround(std::min(1.0, std::fabs(kw) / 100.0) * mr.w / 2);
                    if (len > 0) c.fillRoundRect(kw < 0 ? Rect{mid - len, mr.y, len, 10} : Rect{mid, mr.y, len, 10}, 5, P_->acc);
                }
                c.fillRoundRect({mid - 1, mr.y - 5, 2, 20}, 0, P_->dim);
                yy += 10 + 8;
                c.text(mr.x, capY(yy, fc), "Regen", fc, P_->dim);
                c.text(mr.x + mr.w - c.textWidth("Use", fc), capY(yy, fc), "Use", fc, P_->dim);
                yy += lh(fc);
            }
            if (!k.sub.empty()) { yy += 14; c.text(x + px, capY(yy, fl), k.sub, fl, P_->dim); }
        };
        draw(mx, a); draw(mx + w + gap, b);
        y += ch;
    }
    // ---- details list: priority order, as many rows as fit above the footer rule ----
    {
        y += 22;
        c.text(mx, capY(y, fc), charging ? "Charging details" : "Battery and drive", fc, P_->dim);
        y += lh(fc);
        const int rh = G(52, 44), cols = cw >= 800 ? 2 : 1, gut = 32, colw = (cw - (cols - 1) * gut) / cols, limit = H_ - G(56, 48) - 4;
        int fit = 0; for (int yy = y; yy + rh <= limit; yy += rh) ++fit;
        int n = std::min((int)rows.size(), fit * cols);
        if (cols == 2 && n % 2) --n;                                       // keep rows paired: drop an orphan in the left column
        for (int i = 0; i < n; ++i) {
            const auto& r = *rows[i];
            const int x = mx + (i % cols) * (colw + gut), top = y + (i / cols) * rh;
            c.fillRoundRect({x, top + rh - 1, colw, 1}, 0, P_->line);
            const int cy = top + rh / 2, base = cy + (int)std::lround(fb * 0.36);
            c.text(x, cy, r.label, fl, P_->dim);
            const bool stale = r.level < 0;
            std::string v = stale ? std::string("\xe2\x80\x94") : r.value;
            for (size_t k; (k = v.find(" @ ")) != std::string::npos;) v.replace(k, 3, " at ");   // "25.6 A @ 365 V" reads as "25.6 A at 365 V"
            const Color vc = stale ? P_->dim : r.level == 1 ? P_->accT : r.level == 2 ? P_->warn : P_->text;
            const int uw = stale || r.unit.empty() ? 0 : c.textWidth(r.unit, fl) + 5, vw = c.textWidth(v, fb);
            c.text(x + colw - uw - vw, capB(base, fb), v, fb, vc);
            if (uw) c.text(x + colw - uw + 5, capB(base, fl), r.unit, fl, P_->dim);
        }
    }
    drawFooter(c, {m.energy_link, ""}, m.build);
}

void Menu::drawPlaceholders(Canvas& c, const Model& m) {
    const Layout& L = m.layout;
    auto paint = [&](const Pane& p, Art a, int radius) {
        if (!p.visible || p.live || p.rect.empty()) return;
        const std::vector<uint8_t>& px = placeholderCover(a, p.rect.w, p.rect.h, radius);
        c.drawImage(px.data(), p.rect.w, p.rect.h, p.rect.x, p.rect.y);
    };
    if (m.split_dragging) return;   // divider drag: nothing is painted for the panes (both video layers are hidden, the plain base shows through); the overlay carries only the
                                    // divider band, so the per-step layer convert and the per-frame blend stay tiny. Art/icons here cost a full-window layer per step (measured: still laggy).
    // Z-order is phone (bottom) < camera (top). The overlay sits above BOTH video layers, so: phone art first, then a hole where a LIVE camera window
    // is (it must not be covered by the phone art), then the camera art. A live phone needs no hole: nothing is painted for it, and the camera art above stays.
    if (!m.base_art) {                                  // base_art: the splash is video underneath, so there is no art to paint and no hole to keep in step with the PiP
        paint(L.phone, Art::AndroidAuto, 0);
        if (L.camera.live && L.camera.visible) c.clearRect(L.camera.rect);
    }
    if (m.pip_corners && !m.pip_dragging && m.mode == Mode::Pip && L.camera.live && L.camera.visible && L.camera_radius > 1 && !L.camera.rect.empty()) {
        // Over the splash (base layer, phone not live) the corners show the splash itself; over a live phone picture we do not know the pixels underneath, so a dark fill is used.
        const bool splash = m.base_art && L.phone.visible && !L.phone.live && !L.phone.rect.empty();
        const std::vector<uint8_t>* art = splash ? &placeholderCover(Art::AndroidAuto, L.phone.rect.w, L.phone.rect.h, 0) : nullptr;
        if (splash || !m.corner_restore || !L.phone.live)     // over a live phone the video path puts the phone's own pixels back (corner_restore); otherwise paint the cover
            c.fillRoundCorners(L.camera.rect, L.camera_radius, art ? art->data() : nullptr, splash ? L.phone.rect : Rect{0, 0, 0, 0}, Color{12, 14, 18, 255});
    }
    if (!(L.camera.live && L.camera.visible)) paint(L.camera, Art::Camera, m.mode == Mode::Pip ? L.camera_radius : 0);   // same corner radius as the live picture
}

void Menu::render(Canvas& c, const Model& m, int64_t now) {
    now_ = now;
    P_ = m.light ? &kLight : &kDark;
    c.clear();
    build(m, now);
    const Color white{255, 255, 255, 255};

    if (screen_ == Screen::Hidden || screen_ == Screen::Home) {
        if (m.mode == Mode::Energy) drawEnergyPage(c, m);                // opaque data page under the bar
        else drawPlaceholders(c, m);
        const Layout& L = m.layout;
        for (const auto& w : widgets_) if (w.style == ST_PANE || w.style == ST_CHIP || w.id == ID_SPLIT_HANDLE) drawWidget(c, w);
        if (m.split_dragging && m.split_edge != 0 && !L.split_handle.empty()) {        // edge zone hint while dragging: inside the divider band, left of the grip
            const std::string hint = m.split_edge < 0 ? "Full camera" : "Full Android Auto";                    // short: it must fit left of the grip inside the band
            const int fl = fLabel();
            const Rect b = L.split_handle; const int hh = std::min(b.h, S(40)), hw = c.textWidth(hint, fl) + S(32), hx = std::max(b.x + S(16), (W_ - S(96)) / 2 - S(28) - hw), hy = b.y + (b.h - hh) / 2;
            c.fillRoundRect({hx, hy, hw, hh}, hh / 2, P_->acc); c.textCentered({hx, hy, hw, hh}, hint, fl, white);
        }
        const bool barUp = !bar_.empty();
        if (now - m.mode_changed_ms < kAwakeMs && !m.split_dragging && (screen_ == Screen::Home || awakeAt(now)) && m.mode != Mode::Energy) {   // mode toast under the bar
            const char* name = m.mode == Mode::FullAA ? "Android Auto" : m.mode == Mode::FullCam ? "Camera" : m.mode == Mode::Pip ? "Camera window" : "Split";
            const int ic = m.mode == Mode::FullAA ? ICON_AA : m.mode == Mode::FullCam ? ICON_CAM : m.mode == Mode::Pip ? ICON_PIP : ICON_SPLIT;
            const int fb = fBody(), th = 52, tw = c.textWidth(name, fb) + 28 + 12 + 36;
            const Rect tr{(W_ - tw) / 2, kBarTop + barHeight() + 12, tw, th};
            if (!(L.camera.visible && m.mode != Mode::FullCam && tr.intersects(L.camera.rect))) {
                c.fillRoundRect(tr, th / 2, P_->barBg); c.strokeRoundRect(tr, th / 2, 1, P_->line2);
                drawIcon(c, ic, {tr.x + 18, tr.y + (th - 28) / 2, 28, 28}, P_->text, 1.0);
                c.text(tr.x + 18 + 28 + 12, tr.y + th / 2, name, fb, P_->text);
            }
        }
        if (barUp) {
            c.fillRoundRect(bar_, 16, P_->barBg);
            c.strokeRoundRect(bar_, 16, 1, P_->line2);
            for (const auto& d : bar_divs_) c.fillRoundRect(d, 0, P_->line2);
            for (const auto& w : widgets_) if (w.style == ST_TILE) drawWidget(c, w);
        }
        last_awake_ = awakeAt(now) || screen_ == Screen::Home;
        return;
    }
    if (page(screen_)) {
        pagePass(m, &c);
        for (const auto& w : widgets_) drawWidget(c, w);
        return;
    }
    // ZoneEdit
    const Rect v = m.cam_view;
    const Color dim = P_->shade;
    int x0 = zx0_, y0 = zy0_, x1 = zx1_, y1 = zy1_;
    if (!zone_has_) { x0 = v.x; y0 = v.y; x1 = v.x + v.w; y1 = v.y + v.h; }
    c.fillRoundRect({v.x, v.y, v.w, std::max(0, y0 - v.y)}, 0, dim);
    c.fillRoundRect({v.x, y1, v.w, std::max(0, v.y + v.h - y1)}, 0, dim);
    c.fillRoundRect({v.x, y0, std::max(0, x0 - v.x), std::max(0, y1 - y0)}, 0, dim);
    c.fillRoundRect({x1, y0, std::max(0, v.x + v.w - x1), std::max(0, y1 - y0)}, 0, dim);
    c.strokeRoundRect({x0, y0, x1 - x0, y1 - y0}, 0, S(4), P_->acc);
    for (int cx : {x0, x1}) for (int cy : {y0, y1}) c.fillRoundRect({cx - S(10), cy - S(10), S(20), S(20)}, S(10), white);
    const std::string hint = zone_has_ ? "Area to keep. Drag again to redraw." : "Drag on the picture to choose the area to keep.";
    const int fb = fBody(), hw = c.textWidth(hint, fb) + 48, hh = 56;
    c.fillRoundRect({(W_ - hw) / 2, 24, hw, hh}, 8, P_->surf);
    c.textCentered({(W_ - hw) / 2, 24, hw, hh}, hint, fb, P_->text);
    for (const auto& w : widgets_) drawWidget(c, w);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------------------------------------------------------
Intent Menu::activate(int id, const Model& m) {
    Intent it;
    auto find = [&](int i) -> const Widget* { for (const auto& w : widgets_) if (w.id == i) return &w; return nullptr; };
    const Widget* w = find(id);
    if (w && !w->enabled) return it;
    pressed_ = ID_NONE;
    auto setMode = [&](Mode md) { it.kind = Intent::SetMode; it.i = (int)md; if (screen_ == Screen::Hidden || screen_ == Screen::Home) screen_ = Screen::Home; };   // the bar stays up a moment
    auto setStart = [&](Mode md) { it.kind = Intent::SetStart; it.i = (int)md; };
    switch (id) {
    case ID_HANDLE: screen_ = Screen::Home; break;
    case ID_SETTINGS: screen_ = Screen::Settings; break;
    case ID_PRECOND: it.kind = Intent::SetPrecond; it.i = m.precond ? 0 : 1; if (screen_ == Screen::Hidden) screen_ = Screen::Home; break;   // the bar stays up a moment so the new state is seen
    case ID_CLOSE: screen_ = Screen::Hidden; break;
    case ID_BACK: screen_ = (screen_ == Screen::Debug || screen_ == Screen::Experimental || screen_ == Screen::Connections) ? Screen::Settings : Screen::Hidden; break;
    case ID_DEBUG: screen_ = Screen::Debug; it.kind = Intent::OpenDebug; break;
    case ID_EXPERIMENTAL: screen_ = Screen::Experimental; break;
    case ID_CONNECTIONS: screen_ = Screen::Connections; break;
    case ID_MODE_AA: setMode(Mode::FullAA); break;
    case ID_MODE_CAM: setMode(Mode::FullCam); break;
    case ID_MODE_SPLIT: setMode(Mode::Split); break;
    case ID_MODE_PIP: setMode(Mode::Pip); break;
    case ID_MODE_ENERGY: setMode(Mode::Energy); break;
    case ID_PANE_MAX: it.kind = Intent::SetMode; it.i = (int)Mode::FullCam; break;
    case ID_PANE_CLOSE: it.kind = Intent::SetMode; it.i = (int)Mode::FullAA; break;       // close the camera window -> Android Auto
    case ID_PANE_PIP: it.kind = Intent::SetMode; it.i = (int)Mode::Pip; break;
    case ID_START_AA: setStart(Mode::FullAA); break;
    case ID_START_CAM: setStart(Mode::FullCam); break;
    case ID_START_SPLIT: setStart(Mode::Split); break;
    case ID_START_PIP: setStart(Mode::Pip); break;
    case ID_START_SETTINGS: it.kind = Intent::SetStartSettings; break;
    case ID_START_LAST: it.kind = Intent::SetStartLast; break;
    case ID_CORNER_TL: it.kind = Intent::SetCorner; it.i = (int)Corner::TL; break;
    case ID_CORNER_TR: it.kind = Intent::SetCorner; it.i = (int)Corner::TR; break;
    case ID_CORNER_BL: it.kind = Intent::SetCorner; it.i = (int)Corner::BL; break;
    case ID_CORNER_BR: it.kind = Intent::SetCorner; it.i = (int)Corner::BR; break;
    case ID_SIZE_S: it.kind = Intent::SetSize; it.i = (int)PipSize::S; break;
    case ID_SIZE_M: it.kind = Intent::SetSize; it.i = (int)PipSize::M; break;
    case ID_SIZE_L: it.kind = Intent::SetSize; it.i = (int)PipSize::L; break;
    case ID_SPLIT_169: it.kind = Intent::SetSplit; it.d = 0.0; break;
    case ID_SPLIT_33: it.kind = Intent::SetSplit; it.d = 0.33; break;
    case ID_SPLIT_50: it.kind = Intent::SetSplit; it.d = 0.50; break;
    case ID_SPLIT_67: it.kind = Intent::SetSplit; it.d = 0.67; break;
    case ID_REV_OFF: it.kind = Intent::SetAutoCam; it.i = 0; break;
    case ID_REV_ON: it.kind = Intent::SetAutoCam; it.i = 1; break;
#ifdef AA_BRIDGE_DEBUG_SENSORS   // bench/test builds only
    case ID_DBG_GEAR_T: case ID_DBG_GEAR_P: case ID_DBG_GEAR_R: case ID_DBG_GEAR_D: it.kind = Intent::SetDbgGear; it.i = id - ID_DBG_GEAR_T; break;
    case ID_DBG_DRV_T: case ID_DBG_DRV_PARKED: case ID_DBG_DRV_MOVING: it.kind = Intent::SetDbgDriving; it.i = id - ID_DBG_DRV_T; break;
#endif
    case ID_DBG_NIGHT_T: case ID_DBG_NIGHT_DAY: case ID_DBG_NIGHT_NIGHT: it.kind = Intent::SetDbgNight; it.i = id - ID_DBG_NIGHT_T; break;
    case ID_THEME_AUTO: case ID_THEME_DARK: case ID_THEME_LIGHT: it.kind = Intent::SetTheme; it.i = id - ID_THEME_AUTO; break;
    case ID_DBG_SPLITDRAG_OFF: case ID_DBG_SPLITDRAG_ON: it.kind = Intent::SetSplitDrag; it.i = id - ID_DBG_SPLITDRAG_OFF; break;
    case ID_EXP_HD_OFF: case ID_EXP_HD_PROBE: case ID_EXP_HD_ON: it.kind = Intent::SetExpHdCalling; it.i = id - ID_EXP_HD_OFF; break;
    case ID_EXP_HWDEC_OFF: case ID_EXP_HWDEC_ON: it.kind = Intent::SetExpHwDecode; it.i = id - ID_EXP_HWDEC_OFF; break;
    case ID_EXP_HOMEWIFI_OFF: case ID_EXP_HOMEWIFI_ON: it.kind = Intent::SetExpHomeWifi; it.i = id - ID_EXP_HOMEWIFI_OFF; break;
    case ID_GPS_VEHICLE: case ID_GPS_PHONE: it.kind = Intent::SetGpsSource; it.i = id - ID_GPS_VEHICLE; break;
    case ID_EXP_SPLITCOVER_OFF: case ID_EXP_SPLITCOVER_ON: it.kind = Intent::SetExpSplitCover; it.i = id - ID_EXP_SPLITCOVER_OFF; break;
    case ID_EXP_WAKEZONE_OFF: case ID_EXP_WAKEZONE_ON: it.kind = Intent::SetExpWakeZone; it.i = id - ID_EXP_WAKEZONE_OFF; break;
    case ID_DBG_RESTART: case ID_DBG_REBOOT: case ID_DBG_APPLY_UPDATE:
        if (armed(id)) { it.kind = id == ID_DBG_RESTART ? Intent::SysRestart : id == ID_DBG_REBOOT ? Intent::SysReboot : Intent::SysApplyUpdate; arm_id_ = 0; }
        else { arm_id_ = id; arm_t_ = now_; arm_draw_ = now_; }     // first tap: arm (the same button turns red, "Tap again to confirm", for 3 s)
        break;
    case ID_BT_FORGET0: case ID_BT_FORGET0 + 1: case ID_BT_FORGET0 + 2: case ID_BT_FORGET0 + 3: case ID_BT_RESET:   // Connections: same two-tap rule
        if (!w) break;                                                   // not on screen (no such phone row)
        if (armed(id)) { it.kind = id == ID_BT_RESET ? Intent::BtReset : Intent::BtForget; it.i = id == ID_BT_RESET ? 0 : id - ID_BT_FORGET0; arm_id_ = 0; }
        else { arm_id_ = id; arm_t_ = now_; arm_draw_ = now_; }
        break;
    case ID_CAM_FIT: it.kind = Intent::SetCamFill; it.i = m.prefs.cam_fill ? 0 : 1; break;
    case ID_CAM_MIRROR: it.kind = Intent::SetCamMirror; it.i = m.prefs.cam_mirror ? 0 : 1; break;
    case ID_CAM_FLIP: it.kind = Intent::SetCamFlip; it.i = m.prefs.cam_flip ? 0 : 1; break;
    case ID_CAM_RESET: it.kind = Intent::ResetCamView; break;
    case ID_ZONE_EDIT: case ID_CAM_ZONE: {
        zone_from_settings_ = (id == ID_ZONE_EDIT);
        screen_ = Screen::ZoneEdit; it.kind = Intent::BeginZoneEdit;
        const Rect& v = m.cam_view; const Roi& r = m.prefs.roi;
        zone_has_ = !r.full() && !v.empty();
        zx0_ = v.x + (int)(r.x * v.w); zy0_ = v.y + (int)(r.y * v.h);
        zx1_ = zx0_ + (int)(r.w * v.w); zy1_ = zy0_ + (int)(r.h * v.h);
        break; }
    case ID_ZONE_RESET:
        if (screen_ == Screen::Settings && !w) break;                    // Settings shows "Clear" only while a zone is set
        it.kind = Intent::ResetRoi; zone_has_ = false;
        if (screen_ == Screen::ZoneEdit) screen_ = zone_from_settings_ ? Screen::Settings : Screen::Hidden;
        break;
    case ID_ZONE_CANCEL: screen_ = zone_from_settings_ ? Screen::Settings : Screen::Hidden; it.kind = Intent::EndZoneEdit; zone_has_ = false; break;
    case ID_ZONE_SAVE: {
        const Rect& v = m.cam_view;
        if (!zone_has_ || v.empty()) break;
        it.kind = Intent::SaveRoi;
        it.roi = {double(zx0_ - v.x) / v.w, double(zy0_ - v.y) / v.h, double(zx1_ - zx0_) / v.w, double(zy1_ - zy0_) / v.h};
        it.roi.clamp();
        screen_ = zone_from_settings_ ? Screen::Settings : Screen::Hidden; zone_has_ = false;
        break; }
    default: break;
    }
    return it;
}

void Menu::zoneDrag(int x, int y, bool start, const Model& m) {
    const Rect& v = m.cam_view;
    if (v.empty()) return;
    x = std::clamp(x, v.x, v.x + v.w); y = std::clamp(y, v.y, v.y + v.h);
    if (start) { ax_ = x; ay_ = y; zx0_ = zx1_ = x; zy0_ = zy1_ = y; zone_has_ = false; return; }
    zx0_ = std::min(ax_, x); zx1_ = std::max(ax_, x); zy0_ = std::min(ay_, y); zy1_ = std::max(ay_, y);
    zone_has_ = (zx1_ - zx0_) >= S(24) && (zy1_ - zy0_) >= S(24);
}

bool Menu::tick(int64_t now) {
    bool changed = false;
    // The control bar / window buttons disappear by themselves a few seconds after the last touch (the bar stays on the full-screen camera and Energy).
    // Settings / Debug / zone editor never time out.
    if (screen_ == Screen::Home && !fullPage(mode_) && now - last_activity_ > kAwakeMs) { screen_ = Screen::Hidden; changed = true; }
    if (screen_ == Screen::Hidden && !fullPage(mode_) && awakeAt(now) != last_awake_) changed = true;
    if (arm_id_ && now - arm_t_ >= 3000) { arm_id_ = 0; changed = true; }
    else if (arm_id_ && (screen_ == Screen::Debug || screen_ == Screen::Connections) && now - arm_draw_ >= 100) { arm_draw_ = now; changed = true; }   // the countdown line along the armed button
    return changed;
}

}  // namespace ui
