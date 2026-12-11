// Pult: a universal IR remote for the M5Stack Cardputer and Cardputer ADV.
// https://github.com/pitkadev/pult (MIT license)
//
// The user picks the type of device and its brand; the app then sends the power codes of that
// brand one after another until the device reacts, checks which code it was, and opens the
// remote that code belongs to. Remotes found stay on the home screen.
//
// The database (/pult on the SD card) is made on a PC by tools/mkdb.py from Flipper-IRDB files.
// This file is the device side: keys, the search, the IR LED, the card, settings, the USB
// console. The screens are in ui.cpp, reading the database in db.cpp, encoding signals in ir.cpp.
#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <driver/pcnt.h>
#include <driver/rmt.h>
#include <esp_sleep.h>
#include <soc/gpio_struct.h>
#include <soc/io_mux_reg.h>

#include <algorithm>

#include "board.h"
#include "db.h"
#include "ir.h"
#include "ui.h"

static const char *VERSION = PULT_VERSION;
static const int BAT_PIN = 10;
static const gpio_num_t IR_PIN = GPIO_NUM_44;  // the IR LED of the Cardputer (ADV too)

static LGFX lcd;
static LGFX_Sprite canvas(&lcd);
static Keyboard kbd;
static SPIClass sdSPI(FSPI);

static ui::State S;
static bool dirty = true, moving = false, adv = false;
static uint32_t lastDraw = 0, lastBat = 0, frameMs = 0, lastKey = 0;
static bool dimmed = false;
static const uint32_t DIM_MS = 60000;  // the screen dims after a minute without keys

// ---------------------------------------------------------------- screen and keys

static void show() {
  uint32_t t = millis();
  moving = ui::draw(S, t);
  canvas.pushSprite(0, 0);
  frameMs = millis() - t;
  lastDraw = t;
  dirty = false;
}

struct Key {
  uint8_t code, ch;
};
static std::vector<Key> injected;  // keys sent over USB
static void serialLoop();
static void mountDb();

static bool nextKey(Key &k) {
  if (!injected.empty()) {
    k = injected.front();
    injected.erase(injected.begin());
    return true;
  }
  return kbd.poll(k.code, k.ch);
}

static void readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(BAT_PIN);
  mv = mv / 8 * 2;
  int pct = (mv < 2500 || mv > 4500) ? -1 : constrain(((int)mv - 3300) * 100 / 850, 0, 100);
  if (pct != S.battery) dirty = true;
  S.battery = pct;
}

// Back to the launcher. Launchers that keep apps in other partitions (M5Launcher and the like) start
// themselves after a wake from deep sleep; without a launcher Pult simply starts again.
static void exitToLauncher() {
  Serial.println("BYE");
  Serial.flush();
  lcd.setBrightness(0);
  esp_sleep_enable_timer_wakeup(20000);
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------- the IR LED

static const rmt_channel_t IR_CH = RMT_CHANNEL_0;
static int32_t irCarrier = -1;
static uint8_t irDuty = 0;
static bool irToggle = false;
static std::vector<rmt_item32_t> items;

// The carrier is set up per signal: most are 38 kHz, Sony 40, RC5 36, some raw ones else.
static bool irSetup(uint32_t carrier, uint8_t duty) {
  if ((int32_t)carrier == irCarrier && duty == irDuty) return true;
  if (irCarrier >= 0) rmt_driver_uninstall(IR_CH);
  irCarrier = -1;
  rmt_config_t c = RMT_DEFAULT_CONFIG_TX(IR_PIN, IR_CH);
  c.clk_div = 80;  // 1 µs ticks
  c.mem_block_num = 2;
  c.tx_config.carrier_en = carrier > 0;
  c.tx_config.carrier_freq_hz = carrier ? carrier : 38000;
  c.tx_config.carrier_duty_percent = duty;
  c.tx_config.carrier_level = RMT_CARRIER_LEVEL_HIGH;
  c.tx_config.idle_output_en = true;
  c.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
  if (rmt_config(&c) != ESP_OK || rmt_driver_install(IR_CH, 0, 0) != ESP_OK) return false;
  irCarrier = carrier;
  irDuty = duty;
  return true;
}

// Sends one signal of the database. False if it cannot be encoded.
static bool irSend(const std::string &signal) {
  ir::Wave w;
  if (!ir::encode(signal, irToggle, w)) return false;
  if (signal.compare(0, 4, "P,RC") == 0) irToggle = !irToggle;
  if (!irSetup(w.carrier, w.duty)) return false;
  // RMT halves hold up to 32767 µs: longer ones are split. The whole wave is cut at 1.5 s, and
  // a mark longer than 30 ms (a broken capture) is not sent at all, to spare the LED.
  items.clear();
  bool half = false;
  rmt_item32_t it = {};
  uint32_t total = 0;
  for (size_t i = 0; i < w.us.size() && total < 1500000; i++) {
    bool mark = i % 2 == 0;
    uint32_t d = w.us[i];
    if (mark && d > 30000) return false;
    total += d;
    while (d) {
      uint32_t part = std::min<uint32_t>(d, 32767);
      d -= part;
      if (!half) {
        it.duration0 = part;
        it.level0 = mark;
      } else {
        it.duration1 = part;
        it.level1 = mark;
        items.push_back(it);
        it = {};
      }
      half = !half;
    }
  }
  if (half) {
    it.duration1 = 0;
    it.level1 = 0;
    items.push_back(it);
  }
  S.sentAt = millis();
  esp_err_t e = rmt_write_items(IR_CH, items.data(), items.size(), true);
  return e == ESP_OK;
}

// Measures the LED's carrier: counts its rising edges during a 20 ms mark (USB test "irtest").
static void irSelfTest() {
  pcnt_config_t pc = {};
  pc.pulse_gpio_num = IR_PIN;
  pc.ctrl_gpio_num = PCNT_PIN_NOT_USED;
  pc.channel = PCNT_CHANNEL_0;
  pc.unit = PCNT_UNIT_0;
  pc.pos_mode = PCNT_COUNT_INC;
  pc.neg_mode = PCNT_COUNT_DIS;
  pc.lctrl_mode = PCNT_MODE_KEEP;
  pc.hctrl_mode = PCNT_MODE_KEEP;
  pc.counter_h_lim = 32000;
  pc.counter_l_lim = -1;
  pcnt_unit_config(&pc);
  uint32_t carriers[] = {38000, 36000, 40000, 56000};
  for (uint32_t f : carriers) {
    if (irCarrier >= 0) rmt_driver_uninstall(IR_CH);
    irCarrier = -1;
    if (!irSetup(f, 33)) {
      Serial.printf("IRTEST %u setup failed\n", (unsigned)f);
      continue;
    }
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[IR_PIN]);  // let the counter see the output
    pcnt_counter_pause(PCNT_UNIT_0);
    pcnt_counter_clear(PCNT_UNIT_0);
    pcnt_counter_resume(PCNT_UNIT_0);
    rmt_item32_t one[2] = {};
    one[0].duration0 = 20000;
    one[0].level0 = 1;
    one[0].duration1 = 1000;
    one[0].level1 = 0;
    uint32_t t0 = micros();
    rmt_write_items(IR_CH, one, 2, true);
    uint32_t t1 = micros();
    int16_t n = 0;
    pcnt_get_counter_value(PCNT_UNIT_0, &n);
    Serial.printf("IRTEST carrier %u: %d edges in 20 ms = %u Hz, write took %u us\n", (unsigned)f, n, (unsigned)(n * 50),
                  (unsigned)(t1 - t0));
  }
  // a whole NEC frame: 67 durations, 33 marks
  irSetup(38000, 33);
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[IR_PIN]);
  pcnt_counter_clear(PCNT_UNIT_0);
  uint32_t t0 = micros();
  irSend("P,NEC,4,8");
  uint32_t t1 = micros();
  int16_t n = 0;
  pcnt_get_counter_value(PCNT_UNIT_0, &n);
  ir::Wave w;
  ir::encode("P,NEC,4,8", false, w);
  uint32_t markUs = 0;
  for (size_t i = 0; i < w.us.size(); i += 2) markUs += w.us[i];
  Serial.printf("IRTEST NEC frame: %d edges (expected about %u), %u us (wave %u us)\n", n, (unsigned)(markUs * 38 / 1000),
                (unsigned)(t1 - t0), (unsigned)ir::duration(w));
  // Give the pin back to the RMT alone.
  if (irCarrier >= 0) rmt_driver_uninstall(IR_CH);
  irCarrier = -1;
}

// ---------------------------------------------------------------- settings

static void applyBrightness() { lcd.setBrightness(dimmed ? 8 : kit::backlightLevel(S.bright)); }

static void storeSettings() {
  Preferences p;
  p.begin("pult", false);
  p.putUChar("bright", S.bright);
  p.putUChar("accent", S.accent);
  p.end();
}

// ---------------------------------------------------------------- saved remotes

static void saveList() {
  if (!db::storeSaved(S.saved)) ui::toast(S, kit::IC_ERROR, "Could not write to the SD card", millis());
}

static int savedIndex(uint32_t offset, const std::string &source) {
  for (int i = 0; i < (int)S.saved.size(); i++)
    if (S.saved[i].source == source) return i;
  return -1;
}

static void saveRemote() {
  if (savedIndex(S.remote.offset, S.remote.source) >= 0) return;
  db::Saved v;
  v.name = S.remote.brand;
  v.cat = S.remoteCat;
  v.model = S.remote.model;
  // "Epson EB X7": the brand is already the name
  if (v.model.size() > v.name.size() && strncasecmp(v.model.c_str(), v.name.c_str(), v.name.size()) == 0)
    v.model = v.model.substr(v.name.size() + (v.model[v.name.size()] == ' ' ? 1 : 0));
  v.offset = S.remote.offset;
  v.source = S.remote.source;
  S.saved.insert(S.saved.begin(), v);
  saveList();
  S.isSaved = true;
}

// ---------------------------------------------------------------- opening screens

static void busyNote(const char *t) {
  ui::toast(S, kit::IC_SD, t, millis());
  show();
}

static bool openRemote(uint32_t offset, ui::Screen back) {
  if (!db::loadRemote(offset, S.remote)) {
    ui::toast(S, kit::IC_ERROR, "Cannot read this remote", millis());
    return false;
  }
  S.btnSel = 0;
  S.pressed = -1;
  S.remoteBack = back;
  S.isSaved = savedIndex(S.remote.offset, S.remote.source) >= 0;
  S.screen = ui::REMOTE;
  ui::snap();
  return true;
}

static void openSaved(int i) {
  db::Saved &v = S.saved[i];
  S.remoteCat = v.cat;
  S.variants = 1;
  S.variant = 0;
  S.variantOffsets.clear();
  S.brand = -1;
  if (db::loadRemote(v.offset, S.remote) && S.remote.source == v.source) {
    openRemote(v.offset, ui::HOME);
    return;
  }
  // The database was rebuilt: find the remote by its file.
  busyNote("Looking up the remote…");
  db::Remote r;
  if (!db::findRemote(v.source, r)) {
    ui::toast(S, kit::IC_ERROR, "This remote is no longer in the database", millis());
    return;
  }
  v.offset = r.offset;
  saveList();
  openRemote(r.offset, ui::HOME);
}

static void openCats() {
  S.screen = ui::CATS;
  ui::snap();
}

static void openBrands(int cat) {
  S.cat = cat;
  busyNote("Loading brands…");
  if (!db::loadBrands(S.cats[cat].id, S.brands)) {
    ui::toast(S, kit::IC_ERROR, "Cannot read the brand list", millis());
    return;
  }
  S.toast.clear();
  S.query.clear();
  ui::filterBrands(S);
  S.brandSel = 0;
  S.screen = ui::BRANDS;
  ui::snap();
}

static db::Section scan;
static uint32_t nextAt = 0;

static void startScan(int brand) {
  S.brand = brand;
  const db::Brand &b = S.brands.list[brand];
  busyNote("Getting codes ready…");
  if (!scan.open(S.brands.cat, b.scanOff, b.scanN) || !scan.size()) {
    ui::toast(S, kit::IC_ERROR, b.scanN ? "Cannot read the codes" : "No power codes for this brand", millis());
    return;
  }
  S.toast.clear();
  S.scanTotal = scan.size();
  S.scanPos = -1;
  S.paused = false;
  S.scanDone = false;
  S.proto.clear();
  S.screen = ui::SCAN;
  nextAt = millis() + 900;  // time to aim
  ui::snap();
}

// Sends code i of the scan.
static void sendCode(int i) {
  std::string sig, refs;
  if (!scan.line(i, sig, refs)) return;
  S.proto = ir::protocolName(sig);
  if (!irSend(sig)) S.proto += " (not sent)";
  dirty = true;
}

static void scanTick() {
  if (S.screen != ui::SCAN || S.paused || S.scanDone || S.overlay != ui::NONE) return;
  if ((int32_t)(millis() - nextAt) < 0) return;
  if (S.scanPos + 1 >= S.scanTotal) {
    S.scanDone = true;
    dirty = true;
    return;
  }
  S.scanPos++;
  sendCode(S.scanPos);
  nextAt = millis() + ui::speedMs(S.speed);
}

static void startCheck() {
  if (S.scanPos < 0) return;
  S.checkPos = S.scanPos;
  S.checkTries = 0;
  S.checkNo = false;
  S.screen = ui::CONFIRM;
  show();
  sendCode(S.checkPos);
}

static void found() {
  std::string sig, refs;
  if (!scan.line(S.checkPos, sig, refs)) return;
  S.variantOffsets = db::parseOffsets(refs);
  S.variants = S.variantOffsets.size();
  S.variant = 0;
  S.remoteCat = S.brands.cat == "all" ? "all" : S.brands.cat;
  if (S.variantOffsets.empty() || !openRemote(S.variantOffsets[0], ui::HOME)) return;
  saveRemote();
  ui::toast(S, kit::IC_CHECK, "Found it! Remote saved", millis());
}

static void notThis() {
  S.checkTries++;
  if (S.checkTries >= 3 || S.checkPos == 0) {
    // Not one of the last ones: go on searching after the code sent last.
    S.screen = ui::SCAN;
    S.paused = false;
    nextAt = millis() + 600;
    ui::toast(S, kit::IC_REFRESH, "Searching on", millis());
    return;
  }
  S.checkPos--;
  S.checkNo = false;
  show();
  sendCode(S.checkPos);
}

static void openModels(ui::Screen back) {
  if (S.brand <= 0) return;
  const db::Brand &b = S.brands.list[S.brand];
  busyNote("Loading models…");
  db::Section m;
  S.models.clear();
  S.modelOffsets.clear();
  if (m.open(S.brands.cat, b.modelOff, b.modelN)) {
    for (int i = 0; i < m.size(); i++) {
      std::string name, off;
      if (!m.line(i, name, off)) continue;
      S.models.push_back(name);
      S.modelOffsets.push_back(strtoul(off.c_str(), nullptr, 10));
    }
  }
  S.toast.clear();
  S.modelSel = 0;
  S.modelsBack = back;
  S.screen = ui::MODELS;
  ui::snap();
}

// ---------------------------------------------------------------- keys

static void openSheet(const std::string &title, const std::vector<kit::MenuItem> &items) {
  S.menuTitle = title;
  S.menu = items;
  S.menuSel = 0;
  S.overlay = ui::SHEET;
}

static void runAction(int a) {
  S.overlay = ui::NONE;
  switch (a) {
    case ui::A_OPEN:
      if (S.homeSel > 0) openSaved(S.homeSel - 1);
      break;
    case ui::A_DELETE: {
      kit::Dialog d;
      d.icon = kit::IC_DELETE;
      d.tone = kit::T_ERROR;
      d.title = "Delete remote?";
      d.body = "\"" + S.saved[S.homeSel - 1].name + "\" leaves the home screen. You can always find it again.";
      d.yes = "Delete";
      d.no = "Cancel";
      d.focusYes = false;
      d.action = ui::A_DELETE;
      S.dlg = d;
      S.overlay = ui::DIALOG;
      break;
    }
    case ui::A_SPEED:
      S.speed = (S.speed + 1) % 3;
      ui::toast(S, kit::IC_TIMER, std::string("Speed: ") + ui::speedName(S.speed), millis());
      break;
    case ui::A_MODELS:
      if (S.screen == ui::SCAN) S.paused = true;  // the codes wait while the list is open
      openModels(S.screen);
      break;
    case ui::A_RESTART:
      S.scanPos = -1;
      S.scanDone = false;
      S.paused = false;
      nextAt = millis() + 600;
      break;
    case ui::A_SAVE:
      saveRemote();
      ui::toast(S, kit::IC_PIN, "Saved to the home screen", millis());
      break;
    case ui::A_UNSAVE: {
      int i = savedIndex(S.remote.offset, S.remote.source);
      if (i >= 0) S.saved.erase(S.saved.begin() + i);
      saveList();
      S.isSaved = false;
      ui::toast(S, kit::IC_UNPIN, "Removed from the home screen", millis());
      break;
    }
    case ui::A_VARIANT: {
      if (S.variants < 2) break;
      bool wasSaved = S.isSaved;
      int old = savedIndex(S.remote.offset, S.remote.source);
      S.variant = (S.variant + 1) % S.variants;
      openRemote(S.variantOffsets[S.variant], S.remoteBack);
      if (wasSaved && old >= 0) {
        // keep the variant the user settled on
        S.saved.erase(S.saved.begin() + old);
        saveRemote();
      }
      ui::toast(S, kit::IC_REFRESH, "Variant " + std::to_string(S.variant + 1) + " of " + std::to_string(S.variants), millis());
      break;
    }
    case ui::A_RESCAN:
      openCats();
      break;
    case ui::A_EXIT: {
      kit::Dialog d;
      d.icon = kit::IC_EXIT;
      d.title = "Exit Pult?";
      d.body = "Goes back to your launcher. Without a launcher, Pult starts again.";
      d.yes = "Exit";
      d.no = "Cancel";
      d.focusYes = false;
      d.action = ui::A_EXIT;
      S.dlg = d;
      S.overlay = ui::DIALOG;
      break;
    }
    case ui::A_BRIGHT:
      S.bright = (S.bright + 1) % 5;
      applyBrightness();
      storeSettings();
      openSheet(S.menuTitle, ui::homeMenu(S));  // stays open with the new value
      S.menuSel = ui::menuIndex(S.menu, ui::A_BRIGHT);
      break;
    case ui::A_COLOR:
      S.accent = (S.accent + 1) % kit::themeCount();
      storeSettings();
      openSheet(S.menuTitle, ui::homeMenu(S));
      S.menuSel = ui::menuIndex(S.menu, ui::A_COLOR);
      break;
    case ui::A_ABOUT: {
      kit::Dialog d;
      d.icon = kit::IC_INFO;
      d.title = std::string("Pult ") + VERSION;
      int remotes = 0;
      for (auto &c : S.cats)
        if (c.id == "all") remotes = c.remotes;
      d.body = "Universal IR remote. " + std::to_string(remotes) + " remotes in the database. github.com/pitkadev/pult";
      d.yes = "OK";
      S.dlg = d;
      S.overlay = ui::DIALOG;
      break;
    }
  }
}

static void sendButton(int i) {
  if (i < 0 || i >= (int)S.remote.buttons.size()) return;
  S.pressed = i;
  S.pressedAt = millis();
  S.pressFailed = !irSend(S.remote.buttons[i].signal);
  dirty = true;
}

static uint32_t repeatAt = 0;

static void handleKey(const Key &k) {
  dirty = true;
  uint32_t now = millis();
  if (S.overlay == ui::SHEET) {
    if (k.code == KEY_UP) S.menuSel = std::max(0, S.menuSel - 1);
    else if (k.code == KEY_DOWN) S.menuSel = std::min((int)S.menu.size() - 1, S.menuSel + 1);
    else if (k.code == KEY_ENTER) runAction(S.menu[S.menuSel].action);
    else if (k.code == KEY_ESC || k.code == KEY_TAB || k.code == KEY_BACKSPACE) S.overlay = ui::NONE;
    return;
  }
  if (S.overlay == ui::DIALOG) {
    bool two = !S.dlg.no.empty();
    if (two && (k.code == KEY_LEFT || k.code == KEY_RIGHT || k.code == KEY_TAB)) {
      S.dlg.focusYes = !S.dlg.focusYes;
    } else if (k.code == KEY_ENTER || k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
      bool yes = k.code == KEY_ENTER && (!two || S.dlg.focusYes);
      S.overlay = ui::NONE;
      if (yes && S.dlg.action == ui::A_EXIT) exitToLauncher();
      if (yes && S.dlg.action == ui::A_DELETE && S.homeSel > 0) {
        S.saved.erase(S.saved.begin() + (S.homeSel - 1));
        saveList();
        S.homeSel = std::min<int>(S.homeSel, S.saved.size());
        ui::toast(S, kit::IC_DELETE, "Deleted", now);
      }
    }
    return;
  }

  switch (S.screen) {
    case ui::NODB:
      if (k.code == KEY_ENTER) {
        busyNote("Reading the SD card…");
        S.toast.clear();
        mountDb();
      } else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        runAction(ui::A_EXIT);
      }
      break;

    case ui::HOME: {
      int n = S.saved.size() + 1;
      if (k.code == KEY_UP) S.homeSel = std::max(0, S.homeSel - 1);
      else if (k.code == KEY_DOWN) S.homeSel = std::min(n - 1, S.homeSel + 1);
      else if (k.code == KEY_ENTER) {
        if (S.homeSel == 0 || S.saved.empty()) openCats();
        else openSaved(S.homeSel - 1);
      } else if (k.code == KEY_TAB || k.code == ' ') {
        openSheet(S.homeSel > 0 && !S.saved.empty() ? S.saved[S.homeSel - 1].name : "Pult", ui::homeMenu(S));
      } else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        runAction(ui::A_EXIT);
      }
      break;
    }

    case ui::CATS:
      if (k.code == KEY_UP) S.catSel = std::max(0, S.catSel - 1);
      else if (k.code == KEY_DOWN) S.catSel = std::min((int)S.cats.size() - 1, S.catSel + 1);
      else if (k.code == KEY_ENTER) openBrands(S.catSel);
      else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        S.screen = ui::HOME;
        ui::snap();
      }
      break;

    case ui::BRANDS:
      if (k.code == KEY_UP) S.brandSel = std::max(0, S.brandSel - 1);
      else if (k.code == KEY_DOWN) S.brandSel = std::min((int)S.rows.size() - 1, S.brandSel + 1);
      else if (k.code == KEY_ENTER) {
        if (!S.rows.empty()) startScan(S.rows[S.brandSel]);
      } else if (k.code == KEY_ESC) {
        if (!S.query.empty()) {
          S.query.clear();
          ui::filterBrands(S);
        } else {
          S.screen = ui::CATS;
          ui::snap();
        }
      } else if (k.code == KEY_BACKSPACE) {
        if (!S.query.empty()) {
          S.query.pop_back();
          ui::filterBrands(S);
        } else {
          S.screen = ui::CATS;
          ui::snap();
        }
      } else if (isalnum(k.ch) || (k.ch == ' ' && !S.query.empty()) || k.ch == '-' || k.ch == '&') {
        if (S.query.size() < 20) {
          S.query += (char)k.ch;
          ui::filterBrands(S);
        }
      }
      break;

    case ui::SCAN:
      if (S.scanDone) {
        if (k.code == 'r' || k.code == KEY_ENTER) runAction(ui::A_RESTART);
        else if (k.code == KEY_TAB) openSheet("Search", ui::scanMenu(S));
        else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
          S.screen = ui::BRANDS;
          ui::snap();
        }
        break;
      }
      if (k.code == KEY_ENTER) {
        startCheck();
      } else if (k.code == ' ') {
        S.paused = !S.paused;
        nextAt = now + 300;
      } else if (k.code == KEY_LEFT || k.code == KEY_RIGHT) {
        // Step by hand: pauses the search.
        S.paused = true;
        int to = S.scanPos + (k.code == KEY_LEFT ? -1 : 1);
        if (to >= 0 && to < S.scanTotal) {
          S.scanPos = to;
          sendCode(to);
        }
      } else if (k.code == KEY_UP || k.code == KEY_DOWN) {
        S.speed = k.code == KEY_UP ? std::min(2, S.speed + 1) : std::max(0, S.speed - 1);
        ui::toast(S, kit::IC_TIMER, std::string("Speed: ") + ui::speedName(S.speed), now);
      } else if (k.code == KEY_TAB) {
        openSheet("Search", ui::scanMenu(S));
      } else if (k.code == 'r') {
        runAction(ui::A_RESTART);
      } else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        S.screen = ui::BRANDS;
        ui::snap();
      }
      break;

    case ui::CONFIRM:
      if (k.code == KEY_LEFT || k.code == KEY_RIGHT) S.checkNo = !S.checkNo;
      else if (k.code == KEY_ENTER) {
        if (S.checkNo) notThis();
        else found();
      } else if (k.code == 'y') found();
      else if (k.code == 'n' || k.code == KEY_BACKSPACE) notThis();
      else if (k.code == 'r' || k.code == ' ') sendCode(S.checkPos);
      else if (k.code == KEY_ESC) {
        S.screen = ui::SCAN;
        S.paused = true;
      }
      break;

    case ui::REMOTE: {
      int n = S.remote.buttons.size(), cols = ui::gridCols();
      if (k.code == KEY_UP && S.btnSel >= cols) S.btnSel -= cols;
      else if (k.code == KEY_DOWN && S.btnSel + cols < n) S.btnSel += cols;
      else if (k.code == KEY_DOWN && S.btnSel / cols < (n - 1) / cols) S.btnSel = n - 1;
      else if (k.code == KEY_LEFT && S.btnSel > 0) S.btnSel--;
      else if (k.code == KEY_RIGHT && S.btnSel + 1 < n) S.btnSel++;
      else if (k.code == KEY_ENTER) {
        sendButton(S.btnSel);
        repeatAt = now + 450;
      } else if (k.ch >= '0' && k.ch <= '9') {
        std::string want = std::string("d") + (char)k.ch;
        for (int i = 0; i < n; i++)
          if (S.remote.buttons[i].kind == want) {
            S.btnSel = i;
            sendButton(i);
            break;
          }
      } else if (k.code == KEY_TAB) {
        openSheet(S.remote.brand + " remote", ui::remoteMenu(S));
      } else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        S.screen = S.remoteBack;
        if (S.screen == ui::HOME) {
          int i = savedIndex(S.remote.offset, S.remote.source);
          S.homeSel = i >= 0 ? i + 1 : 0;
        }
        ui::snap();
      }
      break;
    }

    case ui::MODELS:
      if (k.code == KEY_UP) S.modelSel = std::max(0, S.modelSel - 1);
      else if (k.code == KEY_DOWN) S.modelSel = std::min((int)S.models.size() - 1, S.modelSel + 1);
      else if (k.code == KEY_ENTER && !S.models.empty()) {
        S.variants = 1;
        S.variant = 0;
        S.variantOffsets.clear();
        S.remoteCat = S.brands.cat;
        openRemote(S.modelOffsets[S.modelSel], ui::MODELS);
      } else if (k.code == KEY_ESC || k.code == KEY_BACKSPACE) {
        S.screen = S.modelsBack;
        ui::snap();
      }
      break;
  }
}

// Holding Enter on the remote repeats the button (volume, channels, arrows).
static void holdTick() {
  if (S.screen != ui::REMOTE || S.overlay != ui::NONE) return;
  if (kbd.heldKey() != KEY_ENTER) return;
  uint32_t now = millis();
  if ((int32_t)(now - repeatAt) < 0) return;
  sendButton(S.btnSel);
  repeatAt = now + 130;
}

// ---------------------------------------------------------------- USB console
// For tests from a PC: info, key <keys>, shot, irtest, send <signal>, quit.

static String line;

static void cmdShot() {
  show();
  size_t n = (size_t)kit::W * kit::H * 2;
  Serial.printf("SHOT %d %d %u 565\n", kit::W, kit::H, (unsigned)n);
  const uint8_t *b = (const uint8_t *)canvas.getBuffer();
  for (size_t o = 0; o < n; o += 512) Serial.write(b + o, std::min<size_t>(512, n - o));
  Serial.flush();
}

static void cmdKey(const String &args) {
  int p = 0;
  while (p < (int)args.length()) {
    int sp = args.indexOf(' ', p);
    if (sp < 0) sp = args.length();
    String t = args.substring(p, sp);
    uint8_t c = 0;
    if (t == "enter") c = KEY_ENTER;
    else if (t == "esc") c = KEY_ESC;
    else if (t == "up") c = KEY_UP;
    else if (t == "down") c = KEY_DOWN;
    else if (t == "left") c = KEY_LEFT;
    else if (t == "right") c = KEY_RIGHT;
    else if (t == "tab") c = KEY_TAB;
    else if (t == "space") c = ' ';
    else if (t == "bs") c = KEY_BACKSPACE;
    if (c) injected.push_back({c, c});
    else
      for (size_t i = 0; i < t.length(); i++) injected.push_back({(uint8_t)tolower(t[i]), (uint8_t)t[i]});
    p = sp + 1;
  }
  Serial.println("OK");
}

static void runCommand(String c) {
  c.trim();
  int sp = c.indexOf(' ');
  String cmd = sp < 0 ? c : c.substring(0, sp);
  String arg = sp < 0 ? "" : c.substring(sp + 1);
  if (cmd == "info") {
    Serial.printf("Pult %s (%s), heap %u (block %u, lowest %u), screen %d, cats %u, brands %u, saved %u, scan %d/%d, remote %u buttons, frame %u ms\n",
                  VERSION, adv ? "ADV" : "Cardputer", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap(), (int)S.screen,
                  (unsigned)S.cats.size(), (unsigned)S.brands.list.size(), (unsigned)S.saved.size(), S.scanPos, S.scanTotal,
                  (unsigned)S.remote.buttons.size(), (unsigned)frameMs);
  } else if (cmd == "key") {
    cmdKey(arg);
  } else if (cmd == "shot") {
    cmdShot();
  } else if (cmd == "irtest") {
    irSelfTest();
  } else if (cmd == "send") {
    uint32_t t = micros();
    bool ok = irSend(arg.c_str());
    Serial.printf("%s %u us\n", ok ? "SENT" : "FAILED", (unsigned)(micros() - t));
  } else if (cmd == "quit" || cmd == "menu") {
    exitToLauncher();
  } else {
    Serial.println("ERR unknown command");
  }
}

static void serialLoop() {
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (line.length()) {
        String c = line;
        line = "";
        runCommand(c);
      }
    } else if (line.length() < 300) {
      line += ch;
    }
  }
}

// ---------------------------------------------------------------- main

// Mounts the card and reads the database: HOME, or NODB if either is missing.
static void mountDb() {
  // The LoRa cap of the ADV shares the card's SPI pins: keep its radio deselected (CS GPIO5).
  // On the original Cardputer GPIO5 is a keyboard line: leave it alone there.
  if (adv) {
    pinMode(5, OUTPUT);
    digitalWrite(5, HIGH);
  }
  SD.end();
  sdSPI.begin(40, 39, 14, 12);
  S.sdOk = SD.begin(12, sdSPI, 40000000, "/sd") || SD.begin(12, sdSPI, 20000000, "/sd") || SD.begin(12, sdSPI, 4000000, "/sd");
  db::setRoot("/sd");
  if (S.sdOk && db::loadCats(S.cats)) {
    db::loadSaved(S.saved);
    S.screen = ui::HOME;
    S.homeSel = S.saved.empty() ? 0 : 1;
  } else {
    S.screen = ui::NODB;
  }
  ui::snap();
  dirty = true;
}

void setup() {
  Serial.begin(115200);

  Preferences p;
  p.begin("pult", true);
  S.accent = std::min<uint8_t>(kit::themeCount() - 1, p.getUChar("accent", 0));
  S.bright = std::min<uint8_t>(4, p.getUChar("bright", 3));
  p.end();

  lcd.init();
  lcd.setRotation(1);
  canvas.setColorDepth(16);
  canvas.createSprite(kit::W, kit::H);
  ui::begin(&canvas);
  show();
  applyBrightness();
  adv = kbd.begin();
  readBattery();
  mountDb();
  lastKey = millis();
}

void loop() {
  serialLoop();
  Key k;
  if (nextKey(k)) {
    lastKey = millis();
    if (dimmed) {
      dimmed = false;  // the key only wakes the screen
      applyBrightness();
    } else {
      handleKey(k);
    }
  }
  if (!dimmed && S.screen != ui::SCAN && S.screen != ui::CONFIRM && millis() - lastKey > DIM_MS && !kbd.heldKey()) {
    dimmed = true;
    applyBrightness();
  }
  holdTick();
  scanTick();
  if (millis() - lastBat > 15000) {
    lastBat = millis();
    readBattery();
  }
  if (dirty || moving) show();
  delay(moving ? 1 : 5);
}
