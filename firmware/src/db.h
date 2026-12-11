// The remote database on the card (/pult, made by tools/mkdb.py) and the user's saved remotes.
// Plain stdio under a root folder, so the same code reads it on the device (SD mounted at /sd)
// and in the PC simulator.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

namespace db {

struct Cat {
  std::string id, name, icon, one;  // one: a single device of this type, "projector"
  int brands = 0, remotes = 0;
};

// The brands of one device type. Names live in one buffer: the "all" list has 1600 of them.
struct Brand {
  uint32_t name;  // offset into Brands::names
  uint16_t remotes, codes;
  uint32_t scanOff, scanN, modelOff, modelN;
};
struct Brands {
  std::string cat;
  std::vector<Brand> list;  // list[0]: "Unknown brand", every brand together
  std::string names;
  const char *name(int i) const { return names.c_str() + list[i].name; }
};

struct Button {
  std::string kind, label, signal;
};
struct Remote {
  uint32_t offset = 0;
  std::string brand, model, source;
  std::vector<Button> buttons;
};

// A remote the user keeps on the home screen.
struct Saved {
  std::string name;   // "Epson"
  std::string cat;    // device type id
  std::string model;  // model it was found as
  uint32_t offset = 0;
  std::string source;  // file it came from: finds it again if the database was rebuilt
};

void setRoot(const std::string &root);  // "/sd" on the device
bool present();                          // the database is on the card

bool loadCats(std::vector<Cat> &out);
bool loadBrands(const std::string &cat, Brands &out);

// One section of <cat>.dat: the scan (power codes) or the models of a brand.
class Section {
 public:
  bool open(const std::string &cat, uint32_t off, uint32_t lines);
  int size() const { return starts.size(); }
  // Line i split at the tab: for the scan, signal and remote offsets; for models, name and offset.
  bool line(int i, std::string &a, std::string &b);
  void close();

 private:
  std::string path;
  std::vector<uint32_t> starts;
  uint32_t end = 0;
};

bool loadRemote(uint32_t offset, Remote &out);
// The remote that came from this file (after the database was rebuilt). Slow: reads it all.
bool findRemote(const std::string &source, Remote &out);

bool loadSaved(std::vector<Saved> &out);
bool storeSaved(const std::vector<Saved> &list);

std::vector<uint32_t> parseOffsets(const std::string &csv);

}  // namespace db
