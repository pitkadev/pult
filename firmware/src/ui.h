// Every screen of Pult: saved remotes, device types, brands, the search for the code, the check
// of the code found, the remote itself. Built from the small UI kit in kit.h. Portable: the PC
// simulator in sim/ builds it too.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "db.h"
#include "kit.h"

namespace ui {

using namespace kit;

enum Screen : uint8_t { HOME, CATS, BRANDS, SCAN, CONFIRM, REMOTE, MODELS, NODB };
enum Overlay : uint8_t { NONE, SHEET, DIALOG };

enum Action : uint8_t {
  A_NONE,
  A_OPEN,      // home: open the saved remote
  A_DELETE,    // home: remove it from the home screen
  A_SPEED,     // scan: next speed
  A_MODELS,    // the brand's models as a list
  A_RESTART,   // scan: from the first code again
  A_SAVE,      // remote: keep on the home screen
  A_UNSAVE,
  A_VARIANT,   // remote: the next remote with the same power code
  A_RESCAN,    // remote: search this device type again
  A_EXIT,      // back to the launcher (asks first)
  A_BRIGHT,    // home: next brightness
  A_COLOR,     // home: next accent colour
  A_ABOUT,     // home: version and database
};

struct State {
  int battery = -1;
  uint8_t accent = 0;
  uint8_t bright = 3;  // 0..4
  bool sdOk = false;   // the card is mounted (for the "no database" screen)
  Screen screen = HOME;
  Overlay overlay = NONE;

  // home: row 0 finds a new remote, then the saved ones
  std::vector<db::Saved> saved;
  int homeSel = 0;

  // device types
  std::vector<db::Cat> cats;
  int catSel = 0;
  int cat = -1;  // the chosen one

  // brands of that type, filtered by what was typed
  db::Brands brands;
  std::vector<int> rows;  // indices into brands.list
  int brandSel = 0;
  std::string query;
  int brand = -1;  // the chosen one (index into brands.list)

  // the search: codes sent one after another
  int scanPos = -1;  // the code sent last
  int scanTotal = 0;
  bool paused = false;
  bool scanDone = false;  // went through all of them
  uint8_t speed = 1;      // 0 slow, 1 normal, 2 fast
  std::string proto;      // protocol of the last code
  uint32_t sentAt = 0;    // when the LED last sent something

  // the check: is it this code?
  int checkPos = 0;
  int checkTries = 0;
  bool checkNo = false;  // the "no" button has the focus

  // the remote
  db::Remote remote;
  std::string remoteCat;  // device type id it is shown as
  int btnSel = 0;
  int pressed = -1;
  uint32_t pressedAt = 0;
  bool pressFailed = false;
  int variant = 0, variants = 1;  // which of the remotes that share the power code
  bool isSaved = false;
  std::vector<uint32_t> variantOffsets;  // remotes sharing the power code that was found
  Screen remoteBack = HOME;              // where Esc goes from the remote
  Screen modelsBack = SCAN;

  // models of the brand
  std::vector<std::string> models;
  std::vector<uint32_t> modelOffsets;
  int modelSel = 0;

  std::string menuTitle;
  std::vector<MenuItem> menu;
  int menuSel = 0;
  Dialog dlg;

  char toastIcon = 0;
  std::string toast;
  uint32_t toastStart = 0;
};

void begin(LGFX_Sprite *canvas);
bool draw(State &s, uint32_t now);  // true while something moves
void snap();                        // the next frame jumps instead of animating
void toast(State &s, char icon, const std::string &text, uint32_t now);

// Fills rows with the brands whose name has the query in it (all of them without one).
void filterBrands(State &s);

std::vector<MenuItem> homeMenu(const State &s);
std::vector<MenuItem> scanMenu(const State &s);
std::vector<MenuItem> remoteMenu(const State &s);
int menuIndex(const std::vector<MenuItem> &m, int action);  // row of that action, 0 if none

const db::Cat *chosenCat(const State &s);
const char *speedName(uint8_t speed);
uint32_t speedMs(uint8_t speed);  // time between two codes
int gridCols();
std::string catOne(const State &s, const std::string &catId);  // "projector"

}  // namespace ui
