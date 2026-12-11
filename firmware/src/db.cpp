#include "db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace db {
namespace {

std::string root = "/sd";

std::string path(const std::string &name) { return root + "/pult/" + name; }

std::vector<std::string> fields(const std::string &line) {
  std::vector<std::string> out;
  size_t a = 0;
  for (;;) {
    size_t b = line.find('\t', a);
    out.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return out;
}

// Reads a line without its end. False at the end of the file.
bool getLine(FILE *f, std::string &out) {
  out.clear();
  int c;
  while ((c = fgetc(f)) != EOF) {
    if (c == '\n') return true;
    if (c != '\r') out += (char)c;
  }
  return !out.empty();
}

}  // namespace

void setRoot(const std::string &r) { root = r; }

bool present() {
  FILE *f = fopen(path("cats.tsv").c_str(), "r");
  if (!f) return false;
  fclose(f);
  return true;
}

bool loadCats(std::vector<Cat> &out) {
  out.clear();
  FILE *f = fopen(path("cats.tsv").c_str(), "r");
  if (!f) return false;
  std::string l;
  while (getLine(f, l)) {
    auto v = fields(l);
    if (v.size() < 6) continue;
    Cat c;
    c.id = v[0];
    c.name = v[1];
    c.icon = v[2];
    c.brands = atoi(v[3].c_str());
    c.remotes = atoi(v[4].c_str());
    c.one = v[5];
    out.push_back(c);
  }
  fclose(f);
  return !out.empty();
}

bool loadBrands(const std::string &cat, Brands &out) {
  out.cat = cat;
  out.list.clear();
  out.names.clear();
  FILE *f = fopen(path(cat + ".tsv").c_str(), "r");
  if (!f) return false;
  static char buf[512];
  setvbuf(f, nullptr, _IOFBF, 4096);
  while (fgets(buf, sizeof buf, f)) {
    // key, name, remotes, codes, scan offset, scan lines, model offset, model lines
    char *p[8];
    int n = 0;
    char *s = buf;
    p[n++] = s;
    while (*s && n < 8) {
      if (*s == '\t') {
        *s = 0;
        p[n++] = s + 1;
      }
      s++;
    }
    if (n < 8) continue;
    char *nl = strpbrk(p[7], "\r\n");
    if (nl) *nl = 0;
    Brand b;
    b.name = out.names.size();
    out.names.append(p[1]);
    out.names.push_back(0);
    b.remotes = (uint16_t)atoi(p[2]);
    b.codes = (uint16_t)atoi(p[3]);
    b.scanOff = strtoul(p[4], nullptr, 10);
    b.scanN = strtoul(p[5], nullptr, 10);
    b.modelOff = strtoul(p[6], nullptr, 10);
    b.modelN = strtoul(p[7], nullptr, 10);
    out.list.push_back(b);
  }
  fclose(f);
  out.names.shrink_to_fit();
  out.list.shrink_to_fit();
  return !out.list.empty();
}

bool Section::open(const std::string &cat, uint32_t off, uint32_t lines) {
  close();
  path = db::path(cat + ".dat");
  FILE *f = fopen(path.c_str(), "r");
  if (!f) return false;
  static char buf[2048];
  setvbuf(f, nullptr, _IOFBF, 8192);
  fseek(f, off, SEEK_SET);
  uint32_t pos = off;
  starts.reserve(lines);
  bool atStart = true;
  while (starts.size() < lines) {
    size_t n = fread(buf, 1, sizeof buf, f);
    if (!n) break;
    for (size_t i = 0; i < n && starts.size() <= lines; i++) {
      if (atStart) {
        if (starts.size() == lines) break;
        starts.push_back(pos + i);
        atStart = false;
      }
      if (buf[i] == '\n') atStart = true;
    }
    pos += n;
  }
  end = pos;
  fclose(f);
  return starts.size() == lines;
}

bool Section::line(int i, std::string &a, std::string &b) {
  if (i < 0 || i >= (int)starts.size()) return false;
  FILE *f = fopen(path.c_str(), "r");
  if (!f) return false;
  fseek(f, starts[i], SEEK_SET);
  std::string l;
  getLine(f, l);
  fclose(f);
  size_t t = l.find('\t');
  if (t == std::string::npos) return false;
  a = l.substr(0, t);
  b = l.substr(t + 1);
  return true;
}

void Section::close() {
  starts.clear();
  starts.shrink_to_fit();
}

static bool readRemote(FILE *f, Remote &out) {
  std::string l;
  if (!getLine(f, l) || l.empty() || l[0] != '@') return false;
  auto h = fields(l.substr(1));
  if (h.size() < 3) return false;
  out.brand = h[0];
  out.model = h[1];
  out.source = h[2];
  out.buttons.clear();
  while (getLine(f, l) && !l.empty()) {
    auto v = fields(l);
    if (v.size() < 3) continue;
    out.buttons.push_back({v[0], v[1], v[2]});
  }
  return true;
}

bool loadRemote(uint32_t offset, Remote &out) {
  FILE *f = fopen(path("remotes.dat").c_str(), "r");
  if (!f) return false;
  setvbuf(f, nullptr, _IOFBF, 4096);
  fseek(f, offset, SEEK_SET);
  bool ok = readRemote(f, out);
  fclose(f);
  out.offset = offset;
  return ok;
}

bool findRemote(const std::string &source, Remote &out) {
  FILE *f = fopen(path("remotes.dat").c_str(), "r");
  if (!f) return false;
  setvbuf(f, nullptr, _IOFBF, 8192);
  std::string l;
  std::string want = "\t" + source;
  long pos = 0;
  bool found = false;
  for (;;) {
    pos = ftell(f);
    if (!getLine(f, l)) break;
    if (!l.empty() && l[0] == '@' && l.size() >= want.size() && l.compare(l.size() - want.size(), want.size(), want) == 0) {
      fseek(f, pos, SEEK_SET);
      found = readRemote(f, out);
      out.offset = pos;
      break;
    }
  }
  fclose(f);
  return found;
}

bool loadSaved(std::vector<Saved> &out) {
  out.clear();
  FILE *f = fopen(path("my.tsv").c_str(), "r");
  if (!f) return false;
  std::string l;
  while (getLine(f, l)) {
    auto v = fields(l);
    if (v.size() < 5) continue;
    Saved s;
    s.name = v[0];
    s.cat = v[1];
    s.model = v[2];
    s.offset = strtoul(v[3].c_str(), nullptr, 10);
    s.source = v[4];
    out.push_back(s);
  }
  fclose(f);
  return true;
}

bool storeSaved(const std::vector<Saved> &list) {
  std::string tmp = path("my.tmp");
  FILE *f = fopen(tmp.c_str(), "w");
  if (!f) return false;
  for (auto &s : list) fprintf(f, "%s\t%s\t%s\t%u\t%s\n", s.name.c_str(), s.cat.c_str(), s.model.c_str(), (unsigned)s.offset, s.source.c_str());
  bool ok = fclose(f) == 0;
  if (!ok) return false;
  remove(path("my.tsv").c_str());
  return rename(tmp.c_str(), path("my.tsv").c_str()) == 0;
}

std::vector<uint32_t> parseOffsets(const std::string &csv) {
  std::vector<uint32_t> v;
  const char *s = csv.c_str();
  while (*s) {
    char *e;
    v.push_back(strtoul(s, &e, 10));
    if (*e != ',') break;
    s = e + 1;
  }
  return v;
}

}  // namespace db
