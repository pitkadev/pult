// Renders the Pult screens on a PC from a real database: sim <folder with pult/> <out dir>.
#include <stdio.h>

#include <string>

#include "ir.h"
#include "ui.h"

static LGFX_Sprite canvas;
static std::string outDir;
static uint32_t now = 1000;

static void save(const std::string &name) {
  std::string p = outDir + "/" + name + ".ppm";
  FILE *f = fopen(p.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", ui::W, ui::H);
  for (int y = 0; y < ui::H; y++)
    for (int x = 0; x < ui::W; x++) {
      auto c = canvas.readPixelValue(x, y);
      uint16_t v = (uint16_t)((c >> 8) | (c << 8));
      uint8_t rgb[3] = {(uint8_t)(((v >> 11) & 31) * 255 / 31), (uint8_t)(((v >> 5) & 63) * 255 / 63), (uint8_t)((v & 31) * 255 / 31)};
      fwrite(rgb, 1, 3, f);
    }
  fclose(f);
}

static void settle(ui::State &s, const std::string &name, int frames = 60) {
  ui::snap();
  for (int i = 0; i < frames; i++) {
    now += 16;
    if (!ui::draw(s, now) && i > 2) break;
  }
  save(name);
}

static int findBrand(const ui::State &s, const char *name) {
  for (int i = 0; i < (int)s.brands.list.size(); i++)
    if (std::string(s.brands.name(i)) == name) return i;
  return -1;
}

static int findCat(const ui::State &s, const char *id) {
  for (int i = 0; i < (int)s.cats.size(); i++)
    if (s.cats[i].id == id) return i;
  return -1;
}

int main(int argc, char **argv) {
  if (argc < 3) return 1;
  db::setRoot(argv[1]);
  outDir = argv[2];
  canvas.setColorDepth(16);
  canvas.createSprite(ui::W, ui::H);
  ui::begin(&canvas);

  ui::State s;
  s.battery = 78;
  db::loadCats(s.cats);

  s.screen = ui::HOME;
  settle(s, "01-home-empty");

  s.screen = ui::CATS;
  s.catSel = 1;
  settle(s, "02-cats");

  s.cat = findCat(s, "proj");
  db::loadBrands("proj", s.brands);
  ui::filterBrands(s);
  s.screen = ui::BRANDS;
  s.brandSel = 1;
  settle(s, "03-brands");
  s.brandSel = 0;
  settle(s, "04-brands-unknown");
  s.query = "op";
  ui::filterBrands(s);
  settle(s, "05-brands-search");
  s.query.clear();
  ui::filterBrands(s);

  s.brand = findBrand(s, "Epson");
  const db::Brand &b = s.brands.list[s.brand];
  db::Section sec;
  sec.open("proj", b.scanOff, b.scanN);
  s.scanTotal = sec.size();
  s.scanPos = 6;
  std::string sig, refs;
  sec.line(s.scanPos, sig, refs);
  s.proto = ir::protocolName(sig);
  s.screen = ui::SCAN;
  s.sentAt = now + 20 * 16 - 100;
  settle(s, "06-scan", 20);
  s.paused = true;
  settle(s, "07-scan-paused");
  s.paused = false;
  s.scanDone = true;
  settle(s, "08-scan-done");
  s.scanDone = false;

  s.screen = ui::CONFIRM;
  s.checkPos = 6;
  settle(s, "09-confirm", 5);

  sec.line(0, sig, refs);
  auto offs = db::parseOffsets(refs);
  db::loadRemote(offs[0], s.remote);
  s.remoteCat = "proj";
  s.variants = offs.size();
  s.screen = ui::REMOTE;
  settle(s, "10-remote");
  s.btnSel = 9;
  s.pressed = 9;
  s.pressedAt = now + 30 * 16 - 60;
  s.sentAt = s.pressedAt;
  settle(s, "11-remote-press", 30);
  s.pressed = -1;
  s.overlay = ui::SHEET;
  s.menu = ui::remoteMenu(s);
  s.menuTitle = s.remote.brand + " remote";
  settle(s, "12-remote-menu");
  s.overlay = ui::NONE;

  // an air conditioner
  int ac = findCat(s, "ac");
  db::Brands acb;
  db::loadBrands("ac", acb);
  {
    db::Section a;
    a.open("ac", acb.list[1].scanOff, acb.list[1].scanN);
    a.line(0, sig, refs);
    db::loadRemote(db::parseOffsets(refs)[0], s.remote);
    s.btnSel = 0;
    s.variants = 1;
    settle(s, "13-remote-ac");
  }
  (void)ac;

  // a TV
  {
    db::Brands tb;
    db::loadBrands("tv", tb);
    db::Section a;
    a.open("tv", tb.list[1].scanOff, tb.list[1].scanN);
    a.line(0, sig, refs);
    db::loadRemote(db::parseOffsets(refs)[0], s.remote);
    s.btnSel = 4;
    settle(s, "14-remote-tv");
  }

  s.screen = ui::MODELS;
  {
    db::Section m;
    m.open("proj", b.modelOff, b.modelN);
    for (int i = 0; i < m.size(); i++) {
      std::string name, off;
      m.line(i, name, off);
      s.models.push_back(name);
    }
  }
  s.modelSel = 2;
  settle(s, "15-models");

  s.saved = {{"Epson", "proj", "EB X7", 0, ""}, {"Samsung", "tv", "AA59 00602A", 0, ""}, {"Daikin", "ac", "", 0, ""}};
  s.screen = ui::HOME;
  s.homeSel = 1;
  settle(s, "16-home");
  s.homeSel = 0;
  settle(s, "17-home-first");

  s.screen = ui::SCAN;
  s.overlay = ui::SHEET;
  s.menu = ui::scanMenu(s);
  s.menuTitle = "Search";
  settle(s, "18-scan-menu");
  s.overlay = ui::NONE;

  s.screen = ui::REMOTE;
  ui::toast(s, ui::IC_CHECK, "Found it! Remote saved", now);
  ui::draw(s, now + 300);
  save("20-toast");
  s.toast.clear();
  s.screen = ui::NODB;
  s.sdOk = true;
  settle(s, "19-nodb");
  s.sdOk = false;
  settle(s, "19-nosd");

  s.screen = ui::HOME;
  s.homeSel = 1;
  s.overlay = ui::SHEET;
  s.menu = ui::homeMenu(s);
  s.menuTitle = "Epson";
  settle(s, "21-home-menu");
  s.overlay = ui::DIALOG;
  s.dlg = kit::Dialog();
  s.dlg.icon = kit::IC_EXIT;
  s.dlg.title = "Exit Pult?";
  s.dlg.body = "Goes back to your launcher. Without a launcher, Pult starts again.";
  s.dlg.yes = "Exit";
  s.dlg.no = "Cancel";
  s.dlg.focusYes = false;
  settle(s, "22-exit");
  s.dlg = kit::Dialog();
  s.dlg.icon = kit::IC_INFO;
  s.dlg.title = "Pult 1.0.0";
  s.dlg.body = "Universal IR remote. 8285 remotes in the database. github.com/pitkadev/pult";
  s.dlg.yes = "OK";
  settle(s, "23-about");
  printf("rendered to %s\n", outDir.c_str());
  return 0;
}
