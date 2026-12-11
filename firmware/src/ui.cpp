#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "icons_pult.h"

namespace ui {
namespace {

struct Anim {
  ListAnim home, cats, brands, models;
  SheetAnim sheet;
  float dialog = 0;
  float gridScroll = 0, gridHl = 0;
  float progress = 0;
  uint32_t last = 0;
  bool fresh = true;
  Screen lastScreen = NODB;
} an;

lgfx::PointerWrapper icoData[2];
lgfx::VLWfont icoFont[2];

// ---------------------------------------------------------------- icons

std::string icoChar(uint16_t i) {
  unsigned cp = 0xE000 + i;
  char b[4] = {(char)(0xE0 | (cp >> 12)), (char)(0x80 | ((cp >> 6) & 0x3F)), (char)(0x80 | (cp & 0x3F)), 0};
  return b;
}

void ico(uint16_t i, int x, int y, Color c, bool big = false) {
  g->setFont(&icoFont[big ? 1 : 0]);
  g->setTextColor(c);
  g->setTextDatum(lgfx::top_left);
  g->drawString(icoChar(i).c_str(), x, y);
}

uint16_t catIcon(const std::string &name) {
  static const struct {
    const char *n;
    uint16_t i;
  } T[] = {{"TV", ic::I_TV},         {"PROJ", ic::I_PROJ},     {"AC", ic::I_AC},       {"BOX", ic::I_BOX},
           {"AUDIO", ic::I_AUDIO},   {"VIDEO", ic::I_VIDEO},   {"FAN", ic::I_FAN},     {"LIGHT", ic::I_LIGHT},
           {"CAMERA", ic::I_CAMERA}, {"OTHER", ic::I_OTHER},   {"ALL", ic::I_ALL}};
  for (auto &t : T)
    if (name == t.n) return t.i;
  return ic::I_REMOTE;
}

// Icon of a button kind, or -1.
int kindIcon(const std::string &k) {
  static const struct {
    const char *k;
    uint16_t i;
  } T[] = {{"power", ic::I_POWER},       {"on", ic::I_POWER},          {"off", ic::I_POWER},         {"input", ic::I_INPUT},
           {"vol+", ic::I_VOL_UP},       {"vol-", ic::I_VOL_DOWN},     {"mute", ic::I_MUTE},         {"ch+", ic::I_CH_UP},
           {"ch-", ic::I_CH_DOWN},       {"up", ic::I_ARROW_UP},       {"down", ic::I_ARROW_DOWN},   {"left", ic::I_ARROW_LEFT},
           {"right", ic::I_ARROW_RIGHT}, {"ok", ic::I_OK},             {"menu", ic::I_MENU},         {"back", ic::I_BACK},
           {"exit", ic::I_CLOSE},        {"home", ic::I_HOME},         {"info", ic::I_INFO},         {"settings", ic::I_SETTINGS},
           {"play", ic::I_PLAY},         {"pause", ic::I_PAUSE},       {"playpause", ic::I_PLAYPAUSE}, {"stop", ic::I_STOP},
           {"rew", ic::I_REW},           {"fwd", ic::I_FWD},           {"prev", ic::I_PREV},         {"next", ic::I_NEXT},
           {"rec", ic::I_REC},           {"eject", ic::I_EJECT},       {"blank", ic::I_BLANK},       {"freeze", ic::I_FREEZE},
           {"keystone+", ic::I_KEYSTONE}, {"keystone-", ic::I_KEYSTONE}, {"keystone", ic::I_KEYSTONE}, {"focus", ic::I_FOCUS},
           {"zoom+", ic::I_ZOOM_IN},     {"zoom-", ic::I_ZOOM_OUT},    {"zoom", ic::I_ZOOM_IN},      {"aspect", ic::I_ASPECT},
           {"picture", ic::I_PICTURE},   {"bright+", ic::I_BRIGHT_UP}, {"bright-", ic::I_BRIGHT_DOWN}, {"bright", ic::I_BRIGHT_UP},
           {"auto", ic::I_AUTO},         {"sleep", ic::I_SLEEP},       {"subtitle", ic::I_SUBTITLE}, {"audio", ic::I_MUSIC},
           {"guide", ic::I_GUIDE},       {"list", ic::I_LIST},         {"last", ic::I_LAST},         {"temp+", ic::I_TEMP_UP},
           {"temp-", ic::I_TEMP_DOWN},   {"mode", ic::I_MODE},         {"cool", ic::I_COOL},         {"heat", ic::I_HEAT},
           {"dry", ic::I_DRY},           {"fanmode", ic::I_WIND},      {"speed", ic::I_WIND},        {"speed-", ic::I_WIND},
           {"swing", ic::I_SWING},       {"turbo", ic::I_TURBO},       {"red", ic::I_COLOR},         {"green", ic::I_COLOR},
           {"blue", ic::I_COLOR},        {"yellow", ic::I_COLOR},      {"white", ic::I_COLOR},       {"flash", ic::I_AUTO},
           {"fade", ic::I_AUTO}};
  for (auto &t : T)
    if (k == t.k) return t.i;
  return -1;
}

Color kindColor(const std::string &k) {
  if (k == "power" || k == "off") return BAD;
  if (k == "on") return GOOD;
  if (k == "red") return 0xFF5555;
  if (k == "green") return 0x44DD77;
  if (k == "blue") return 0x4D8DFF;
  if (k == "yellow") return 0xFFD23F;
  if (k == "white") return WHITE;
  if (k == "cool") return 0x5AC8FA;
  if (k == "heat" || k == "temp+") return 0xFF9A3D;
  if (k == "temp-") return 0x5AC8FA;
  return 0;
}

// The battery and, while the LED sends, the IR sign.
void header(const State &s, const char *title, uint32_t now) {
  bool ir = now - s.sentAt < 260;
  kit::header(title, s.battery, 0);
  if (ir) {
    int x = s.battery < 0 ? W - 24 : W - 8 - 22 - 4 - textW(std::to_string(s.battery) + "%", F_SMALL) - 22;
    ico(ic::I_SIGNAL, x, 3, accent());
  }
}

// The app's own title line on the home screen.
void logoHeader(const State &s, uint32_t now) {
  header(s, "", now);
  g->fillRect(0, 0, 150, HEAD - 1, BG);  // kit's header has a back arrow there
  rrect(6, 3, 16, 16, 5, accent());
  ico(ic::I_REMOTE, 6, 3, BG);
  text("Pult", 28, 17, TEXT, F_TITLE);
}

void button(const std::string &label, int x, int y, int w, bool focus, Color c) {
  rrect(x, y, w, 22, 11, focus ? c : SURFACE2);
  text(label, x + w / 2, y + 16, focus ? BG : TEXT2, F_BODY, CENTER);
}

std::string plural(int n, const char *one, const char *many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// ---------------------------------------------------------------- home

void homeRow(void *ctx, int i, int y, int h, float f) {
  const State &s = *(const State *)ctx;
  Color card = selCard();
  if (f > 0.01f) rrect(4, y + 1, W - 12, h - 2, 9, mix(BG, card, f));
  bool big = f > 0.5f;
  int ts = 16 + (int)lroundf(10 * f);
  int tx = 8 + (int)lroundf(4 * f), ty = y + (h - ts) / 2;
  int nx = 30 + (int)lroundf(16 * f);
  Font nf = big ? F_TITLE : F_BODY;
  std::string name, sub;
  if (i == 0) {
    rrect(tx, ty, ts, ts, ts * 3 / 10, mix(SURFACE2, accent(), 0.35f + 0.65f * f));
    ico(ic::I_ADD, tx + (ts - 16) / 2, ty + (ts - 16) / 2, f > 0.5f ? BG : TEXT);
    name = "Find a new remote";
    sub = "Pult finds the code for you";
  } else {
    const db::Saved &v = s.saved[i - 1];
    tile(v.name, tx, ty, ts, big ? F_TITLE : F_SMALL);
    name = v.name;
    sub = catOne(s, v.cat);
    if (!v.model.empty()) sub += " · " + v.model;
    if (!big) {
      std::string one = catOne(s, v.cat);
      text(one, W - 14, y + 14, TEXT3, F_SMALL, RIGHT);
    }
  }
  int right = W - 14 - (big || i == 0 ? 0 : textW(catOne(s, i ? s.saved[i - 1].cat : ""), F_SMALL) + 6);
  text(fit(name, right - 2 - nx, nf), nx, y + 15 + (int)lroundf(f), mix(TEXT2, TEXT, f), nf);
  if (f < 0.7f) return;
  Color subColor = mix(card, mix(TEXT2, accent(), 0.25f), (f - 0.7f) / 0.3f);
  text(fit(sub, W - 16 - nx, F_SMALL), nx, y + h - 6, subColor, F_SMALL);
}

bool drawHome(State &s, float k, uint32_t now) {
  logoHeader(s, now);
  if (s.saved.empty()) {
    ico(ic::I_REMOTE, (W - 30) / 2, 28, accent(), true);
    text("No remotes yet", W / 2, 78, TEXT, F_TITLE, CENTER);
    text("Pick the device type and brand,", W / 2, 95, TEXT2, F_SMALL, CENTER);
    text("and Pult will find the right code", W / 2, 109, TEXT2, F_SMALL, CENTER);
    footer({{"Enter", "Find a remote"}, {"Tab", "Menu"}});
    return false;
  }
  bool moving = drawList(an.home, s.saved.size() + 1, s.homeSel, k, an.fresh, homeRow, &s);
  if (s.homeSel == 0)
    footer({{"Enter", "Find"}, {"Tab", "Menu"}});
  else
    footer({{"Enter", "Open"}, {"Tab", "Menu"}});
  return moving;
}

// ---------------------------------------------------------------- device types

void catRow(void *ctx, int i, int y, int h, float f) {
  const State &s = *(const State *)ctx;
  const db::Cat &c = s.cats[i];
  if (f > 0.01f) rrect(4, y + 1, W - 12, h - 2, 9, mix(BG, selCard(), f));
  bool big = f > 0.5f;
  int ts = 16 + (int)lroundf(10 * f);
  int tx = 8 + (int)lroundf(4 * f), ty = y + (h - ts) / 2;
  if (f > 0.01f) rrect(tx, ty, ts, ts, ts * 3 / 10, mix(BG, accent(), f));
  ico(catIcon(c.icon), tx + (ts - 16) / 2, ty + (ts - 16) / 2, mix(TEXT2, BG, f));
  int nx = 30 + (int)lroundf(16 * f);
  Font nf = big ? F_TITLE : F_BODY;
  std::string count = plural(c.brands, "brand", "brands");
  int right = W - 14;
  text(fit(c.name, right - 2 - nx, nf), nx, y + 15 + (int)lroundf(f), mix(TEXT2, TEXT, f), nf);
  if (f < 0.7f) return;
  Color subColor = mix(selCard(), mix(TEXT2, accent(), 0.25f), (f - 0.7f) / 0.3f);
  text(count + " · " + plural(c.remotes, "remote", "remotes"), nx, y + h - 6, subColor, F_SMALL);
}

bool drawCats(State &s, float k, uint32_t now) {
  header(s, "Device type", now);
  bool moving = drawList(an.cats, s.cats.size(), s.catSel, k, an.fresh, catRow, &s);
  footer({{"Enter", "Select"}, {"Esc", "Back"}});
  return moving;
}

// ---------------------------------------------------------------- brands

void brandRow(void *ctx, int i, int y, int h, float f) {
  const State &s = *(const State *)ctx;
  int bi = s.rows[i];
  const db::Brand &b = s.brands.list[bi];
  if (f > 0.01f) rrect(4, y + 1, W - 12, h - 2, 9, mix(BG, selCard(), f));
  bool big = f > 0.5f;
  int ts = 16 + (int)lroundf(10 * f);
  int tx = 8 + (int)lroundf(4 * f), ty = y + (h - ts) / 2;
  int nx = 30 + (int)lroundf(16 * f);
  Font nf = big ? F_TITLE : F_BODY;
  std::string name, sub, right;
  if (bi == 0) {
    rrect(tx, ty, ts, ts, ts * 3 / 10, mix(SURFACE2, accent(), 0.35f + 0.65f * f));
    ico(ic::I_HELP, tx + (ts - 16) / 2, ty + (ts - 16) / 2, f > 0.5f ? BG : TEXT);
    name = "Unknown brand";
    sub = "Try all " + plural(b.scanN, "code", "codes") + " in a row";
  } else {
    tile(s.brands.name(bi), tx, ty, ts, big ? F_TITLE : F_SMALL);
    name = s.brands.name(bi);
    sub = plural(b.remotes, "remote", "remotes") + " · " + plural(b.codes, "code", "codes");
    right = std::to_string(b.remotes);
  }
  int rx = W - 14;
  if (!big && !right.empty()) {
    text(right, rx, y + 14, TEXT3, F_SMALL, RIGHT);
    rx -= textW(right, F_SMALL) + 6;
  }
  text(fit(name, rx - 2 - nx, nf), nx, y + 15 + (int)lroundf(f), mix(TEXT2, TEXT, f), nf);
  if (f < 0.7f) return;
  Color subColor = mix(selCard(), mix(TEXT2, accent(), 0.25f), (f - 0.7f) / 0.3f);
  text(fit(sub, W - 16 - nx, F_SMALL), nx, y + h - 6, subColor, F_SMALL);
}

bool drawBrands(State &s, float k, uint32_t now) {
  bool searching = !s.query.empty();
  const db::Cat *c = chosenCat(s);
  header(s, searching ? "" : c ? c->name.c_str() : "", now);
  if (searching) {
    int w = 140;
    rrect(20, 2, w, 18, 9, SURFACE2);
    ico(ic::I_SEARCH, 23, 3, TEXT3);
    std::string q = s.query;
    while (q.size() > 1 && textW(q, F_BODY) > w - 34) q.erase(0, 1);
    text(q, 41, 16, TEXT, F_BODY);
    if ((now / 500) % 2 == 0) g->fillRect(42 + textW(q, F_BODY), 5, 1, 12, accent());
  }
  if (s.rows.empty()) {
    ico(ic::I_SEARCH, (W - 30) / 2, 30, TEXT3, true);
    text("No such brand", W / 2, 80, TEXT, F_TITLE, CENTER);
    text("Try \"Unknown brand\" at the top", W / 2, 96, TEXT2, F_SMALL, CENTER);
    footer({{"Esc", "Clear"}});
    return true;
  }
  bool moving = drawList(an.brands, s.rows.size(), s.brandSel, k, an.fresh, brandRow, &s);
  if (searching)
    footer({{"Enter", "Find code"}, {"Esc", "Clear"}});
  else
    footer({{"A-Z", "Search"}, {"Enter", "Find code"}});
  return moving || searching;
}

// ---------------------------------------------------------------- the search

const char *scanName(const State &s) {
  if (s.brand <= 0) return "All brands";
  return s.brands.name(s.brand);
}

bool drawScan(State &s, float k, uint32_t now) {
  const db::Cat *c = chosenCat(s);
  header(s, scanName(s), now);
  if (s.scanDone) {
    ico(ic::I_HELP, (W - 30) / 2, 28, WARN, true);
    text("No more codes", W / 2, 78, TEXT, F_TITLE, CENTER);
    text(s.brand > 0 ? "None worked? Try \"Unknown brand\"" : "None worked? Make sure the IR", W / 2, 95, TEXT2, F_SMALL, CENTER);
    text(s.brand > 0 ? "or another device type" : "window points at the device", W / 2, 109, TEXT2, F_SMALL, CENTER);
    footer({{"R", "Restart"}, {"Tab", "More"}, {"Esc", "Back"}});
    return false;
  }
  bool sending = now - s.sentAt < 260;
  // The device type in a square; while the LED sends, rings go out from it.
  const int bx = 12, by = 30, bs = 44;
  if (sending && !s.paused) {
    float t = (now - s.sentAt) / 260.0f;
    int grow = (int)(t * 10);
    rrect(bx - grow, by - grow, bs + 2 * grow, bs + 2 * grow, 14 + grow, mix(BG, accent(), 0.5f * (1 - t)));
  }
  rrect(bx, by, bs, bs, 13, s.paused ? SURFACE2 : selCard());
  ico(c ? catIcon(c->icon) : ic::I_REMOTE, bx + 7, by + 7, s.paused ? TEXT2 : accent(), true);

  char t[48];
  int shown = std::max(0, s.scanPos) + 1;
  snprintf(t, sizeof t, "Code %d of %d", shown, s.scanTotal);
  text(t, 66, 45, TEXT, F_TITLE);
  std::string one = c ? c->one : "device";
  if (s.paused)
    text("Paused: arrows step codes", 66, 62, WARN, F_SMALL);
  else
    text(fit("Point me at the " + one, W - 72, F_SMALL), 66, 62, TEXT2, F_SMALL);
  text(fit(s.proto.empty() ? "" : s.proto + " · speed: " + speedName(s.speed), W - 72, F_SMALL), 66, 76, TEXT3, F_SMALL);

  // progress
  const int px = 12, pw = W - 24, py = 92;
  float target = s.scanTotal ? (float)shown / s.scanTotal : 0;
  bool moving = approach(an.progress, target, an.fresh ? 1 : k, 0.001f);
  rrect(px, py, pw, 6, 3, SURFACE2);
  int fw = (int)(pw * an.progress);
  if (fw > 0) rrect(px, py, std::max(6, fw), 6, 3, s.paused ? TEXT3 : accent());
  text("Device reacted? Press Enter right away", W / 2, 112, TEXT2, F_SMALL, CENTER);

  if (s.paused)
    footer({{"Enter", "It worked!"}, {"Space", "Resume"}});
  else
    footer({{"Enter", "It worked!"}, {"Space", "Pause"}});
  return true;  // the rings and the next code
}

// ---------------------------------------------------------------- the check

void drawConfirm(State &s, uint32_t now) {
  header(s, "Check", now);
  bool sending = now - s.sentAt < 260;
  const int bx = 12, by = 30, bs = 44;
  rrect(bx, by, bs, bs, 13, selCard());
  ico(ic::I_SIGNAL, bx + 7, by + 7, sending ? WHITE : accent(), true);
  char t[48];
  snprintf(t, sizeof t, "Code %d again", s.checkPos + 1);
  text(t, 66, 45, TEXT, F_TITLE);
  text("Did the device react", 66, 62, TEXT2, F_SMALL);
  text("to this code?", 66, 76, TEXT2, F_SMALL);
  // Two buttons: yes / no, both answers with their own keys.
  int bw = 104;
  button("Yes, it did", W / 2 - bw - 4, 88, bw, !s.checkNo, GOOD);
  button("No", W / 2 + 4, 88, bw, s.checkNo, TEXT2);
  footer({{"Enter", "Answer"}, {"R", "Resend"}});
}

// ---------------------------------------------------------------- the remote

const int GRID_TOP = 25, GRID_ROWS = 4, CELL_H = 20, CELL_GAP = 3, GRID_X = 6, COLS = 2;

void drawCell(const State &s, int i, int x, int y, int w, uint32_t now) {
  const db::Button &b = s.remote.buttons[i];
  bool on = i == s.btnSel;
  bool flash = i == s.pressed && now - s.pressedAt < 200;
  Color bg = on ? accent() : SURFACE;
  if (flash) bg = s.pressFailed ? BAD : mix(accent(), WHITE, 0.45f);
  rrect(x, y, w, CELL_H, 7, bg);
  int ic = kindIcon(b.kind);
  int tx = x + 8;
  Color kc = kindColor(b.kind);
  if (ic >= 0) {
    ico(ic, x + 4, y + 2, on ? BG : kc ? kc : TEXT2);
    tx = x + 23;
  }
  Font f = textW(b.label, F_BODY) <= x + w - 5 - tx ? F_BODY : F_SMALL;
  text(fit(b.label, x + w - 5 - tx, f), tx, y + 15, on ? BG : TEXT, f);
}

bool drawRemote(State &s, float k, uint32_t now) {
  std::string title = s.remote.brand;
  header(s, fit(title, 120, F_TITLE).c_str(), now);
  int n = s.remote.buttons.size();
  if (!n) {
    ico(ic::I_REMOTE, (W - 30) / 2, 30, TEXT3, true);
    text("This remote has no buttons", W / 2, 80, TEXT, F_TITLE, CENTER);
    footer({{"Esc", "Back"}});
    return false;
  }
  s.btnSel = std::max(0, std::min(n - 1, s.btnSel));
  int rows = (n + COLS - 1) / COLS;
  int selRow = s.btnSel / COLS;
  static int top = 0;
  if (an.fresh) top = std::max(0, std::min(selRow - 1, rows - GRID_ROWS));
  if (selRow < top) top = selRow;
  if (selRow > top + GRID_ROWS - 1) top = selRow - GRID_ROWS + 1;
  top = std::max(0, std::min(std::max(0, rows - GRID_ROWS), top));
  bool moving = approach(an.gridScroll, top, an.fresh ? 1 : k, 0.01f);

  const int step = CELL_H + CELL_GAP;
  const int w = (W - 2 * GRID_X - (rows > GRID_ROWS ? 5 : 0) - CELL_GAP) / COLS;
  g->setClipRect(0, GRID_TOP, W, GRID_ROWS * step - CELL_GAP);
  for (int i = 0; i < n; i++) {
    int r = i / COLS, c = i % COLS;
    int y = GRID_TOP + (int)lroundf((r - an.gridScroll) * step);
    if (y + CELL_H <= GRID_TOP || y >= GRID_TOP + GRID_ROWS * step) continue;
    drawCell(s, i, GRID_X + c * (w + CELL_GAP), y, w, now);
  }
  g->clearClipRect();
  if (rows > GRID_ROWS) scrollbar(W - 4, GRID_TOP + 2, GRID_ROWS * step - CELL_GAP - 4, an.gridScroll, GRID_ROWS, rows);

  // Model and which variant, in the header line after the title.
  std::string sub = s.variants > 1 ? "variant " + std::to_string(s.variant + 1) + "/" + std::to_string(s.variants) : "";
  if (!sub.empty()) text(sub, 24 + textW(fit(title, 120, F_TITLE), F_TITLE) + 6, 16, TEXT3, F_SMALL);
  footer({{"Enter", "Press"}, {"Tab", "More"}, {"Esc", "Back"}});
  return moving || now - s.pressedAt < 260 || now - s.sentAt < 300;
}

// ---------------------------------------------------------------- models

void modelRow(void *ctx, int i, int y, int h, float f) {
  const State &s = *(const State *)ctx;
  if (f > 0.01f) rrect(4, y + 1, W - 12, h - 2, 9, mix(BG, selCard(), f));
  bool big = f > 0.5f;
  int nx = 12 + (int)lroundf(4 * f);
  Font nf = big ? F_TITLE : F_BODY;
  if (!big) {
    text(fit(s.models[i], W - 16 - nx, nf), nx, y + 15, TEXT2, nf);
    return;
  }
  text(fit(s.models[i], W - 22 - nx, F_TITLE), nx, y + 15 + (int)lroundf(f), TEXT, F_TITLE);
  Color subColor = mix(selCard(), mix(TEXT2, accent(), 0.25f), (f - 0.7f) / 0.3f);
  if (f >= 0.7f) text("Enter: open this remote", nx, y + h - 6, subColor, F_SMALL);
}

bool drawModels(State &s, float k, uint32_t now) {
  std::string title = std::string(scanName(s)) + " models";
  header(s, fit(title, 160, F_TITLE).c_str(), now);
  if (s.models.empty()) {
    ico(ic::I_LIST, (W - 16) / 2, 40, TEXT3);
    text("The list is empty", W / 2, 80, TEXT, F_TITLE, CENTER);
    footer({{"Esc", "Back"}});
    return false;
  }
  bool moving = drawList(an.models, s.models.size(), s.modelSel, k, an.fresh, modelRow, &s);
  footer({{"Enter", "Open remote"}, {"Esc", "Back"}});
  return moving;
}

}  // namespace

// ---------------------------------------------------------------- public

void begin(LGFX_Sprite *canvas) {
  kit::begin(canvas);
  icoData[0].set(font_pult16, sizeof font_pult16);
  icoFont[0].loadFont(&icoData[0]);
  icoData[1].set(font_pult30, sizeof font_pult30);
  icoFont[1].loadFont(&icoData[1]);
}

void snap() { an.fresh = true; }

void toast(State &s, char ic, const std::string &t, uint32_t now) {
  s.toastIcon = ic;
  s.toast = t;
  s.toastStart = now;
}

bool draw(State &s, uint32_t now) {
  if (s.screen != an.lastScreen) {
    an.fresh = true;
    an.lastScreen = s.screen;
  }
  float dt = now - an.last;
  an.last = now;
  float k = an.fresh ? 1 : 1 - expf(-std::min(dt, 200.0f) / 50.0f);
  bool moving = false;

  setAccent(s.accent);
  g->clearClipRect();
  g->fillSprite(BG);
  switch (s.screen) {
    case HOME:
      moving |= drawHome(s, k, now);
      break;
    case CATS:
      moving |= drawCats(s, k, now);
      break;
    case BRANDS:
      moving |= drawBrands(s, k, now);
      break;
    case SCAN:
      moving |= drawScan(s, k, now);
      break;
    case CONFIRM:
      drawConfirm(s, now);
      moving = true;
      break;
    case REMOTE:
      moving |= drawRemote(s, k, now);
      break;
    case MODELS:
      moving |= drawModels(s, k, now);
      break;
    case NODB:
      logoHeader(s, now);
      if (!s.sdOk)
        emptyState(IC_NO_SD, WARN, "No SD card", "Insert a microSD card with the pult folder on it, then press Enter.");
      else
        emptyState(IC_NO_SD, WARN, "No remote database", "Put the pult folder from pult-db.zip on the SD card.");
      footer({{"Enter", "Retry"}, {"Esc", "Exit"}});
      break;
  }
  moving |= approach(an.sheet.shown, s.overlay == SHEET ? 1 : 0, an.fresh ? 1 : k, 0.004f);
  moving |= approach(an.dialog, s.overlay == DIALOG ? 1 : 0, an.fresh ? 1 : k, 0.004f);
  if (an.sheet.shown > 0) moving |= drawSheet(an.sheet, s.overlay == SHEET, k, s.menuTitle, "", "", s.menu, s.menuSel);
  if (an.dialog > 0) drawDialog(s.dlg, an.dialog);
  if (s.overlay != NONE) s.toast.clear();
  moving |= kit::drawToast(s.toastIcon, s.toast, s.toastStart, now);
  an.fresh = false;
  return moving;
}

const db::Cat *chosenCat(const State &s) { return s.cat >= 0 && s.cat < (int)s.cats.size() ? &s.cats[s.cat] : nullptr; }

std::string catOne(const State &s, const std::string &id) {
  for (auto &c : s.cats)
    if (c.id == id) return c.one;
  return "device";
}

const char *speedName(uint8_t speed) {
  static const char *n[] = {"slow", "normal", "fast"};
  return n[speed % 3];
}

uint32_t speedMs(uint8_t speed) {
  static const uint32_t ms[] = {2000, 1100, 550};
  return ms[speed % 3];
}

int gridCols() { return COLS; }

void filterBrands(State &s) {
  s.rows.clear();
  std::string q;
  for (char c : s.query) q += (char)tolower((unsigned char)c);
  for (int i = 0; i < (int)s.brands.list.size(); i++) {
    if (q.empty()) {
      s.rows.push_back(i);
      continue;
    }
    if (i == 0) continue;
    std::string n = s.brands.name(i);
    for (auto &c : n) c = (char)tolower((unsigned char)c);
    if (n.find(q) != std::string::npos) s.rows.push_back(i);
  }
  // Names that start with it first.
  if (!q.empty())
    std::stable_sort(s.rows.begin(), s.rows.end(), [&](int a, int b) {
      auto starts = [&](int i) {
        const char *n = s.brands.name(i);
        for (size_t k = 0; k < q.size(); k++)
          if (!n[k] || tolower((unsigned char)n[k]) != q[k]) return false;
        return true;
      };
      return starts(a) && !starts(b);
    });
  s.brandSel = 0;
}

std::vector<MenuItem> homeMenu(const State &s) {
  std::vector<MenuItem> m;
  if (s.homeSel > 0 && !s.saved.empty()) {
    m.push_back({IC_PLAY, "Open", A_OPEN, false});
    m.push_back({IC_DELETE, "Delete", A_DELETE, true});
  }
  m.push_back({IC_BRIGHT, "Brightness: " + std::to_string(s.bright + 1) + " of 5", A_BRIGHT, false});
  m.push_back({IC_PALETTE, std::string("Color: ") + themeName(s.accent), A_COLOR, false});
  m.push_back({IC_INFO, "About Pult", A_ABOUT, false});
  m.push_back({IC_LEFT, "Exit to launcher", A_EXIT, false});
  return m;
}

int menuIndex(const std::vector<MenuItem> &m, int action) {
  for (int i = 0; i < (int)m.size(); i++)
    if (m[i].action == action) return i;
  return 0;
}

std::vector<MenuItem> scanMenu(const State &s) {
  std::vector<MenuItem> m;
  m.push_back({IC_TIMER, std::string("Speed: ") + speedName(s.speed), A_SPEED, false});
  if (s.brand > 0) m.push_back({IC_SORT, "Pick the model from a list", A_MODELS, false});
  m.push_back({IC_REFRESH, "Start over", A_RESTART, false});
  return m;
}

std::vector<MenuItem> remoteMenu(const State &s) {
  std::vector<MenuItem> m;
  if (s.isSaved)
    m.push_back({IC_UNPIN, "Remove from home screen", A_UNSAVE, false});
  else
    m.push_back({IC_PIN, "Save to home screen", A_SAVE, false});
  if (s.variants > 1)
    m.push_back({IC_REFRESH, "Try another variant (" + std::to_string((s.variant + 1) % s.variants + 1) + " of " + std::to_string(s.variants) + ")", A_VARIANT, false});
  if (s.brand > 0) m.push_back({IC_SORT, "All models of this brand", A_MODELS, false});
  m.push_back({IC_SETTINGS, "Find the remote again", A_RESCAN, false});
  return m;
}

}  // namespace ui
