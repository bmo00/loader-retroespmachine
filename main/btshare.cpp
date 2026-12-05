#include "btshare.h"
#include <algorithm>
#include <string.h>
#include <stdio.h>

static const uint32_t TAG_BASE = ('B' << 24) | ('T' << 16);

bool btTagKey(const char * key, char & kind, int & index) {
  if (strlen(key) != 8) return false;
  uint32_t tag = 0;
  for (int i = 0; i < 8; ++i) {
    char c = key[i];
    int v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (v < 0) return false;
    tag = tag << 4 | v;
  }
  if ((tag & 0xFFFF0000u) != TAG_BASE) return false;
  char k = (char)(tag >> 8 & 0xFF);
  if (k != 'L' && k != 'D') return false;
  kind = k;
  index = tag & 0xFF;
  return true;
}

std::string btKeyName(char kind, int index) {
  char t[9];
  snprintf(t, sizeof(t), "%08X", (unsigned)(TAG_BASE | (uint8_t) kind << 8 | (index & 0xFF)));
  return t;
}

bool btRecord(char kind, const uint8_t * data, size_t size, BtRecord & r) {
  size_t want = kind == 'L' ? BT_LINK_KEY_SIZE : kind == 'D' ? BT_LE_ENTRY_SIZE : 0;
  if (!want || size != want) return false;
  r.kind = kind;
  r.seq = data[0] | data[1] << 8 | data[2] << 16 | (uint32_t) data[3] << 24;
  // link key: the address after seq_nr; LE entry: after seq_nr and addr_type (an int)
  memcpy(r.addr, data + (kind == 'L' ? 4 : 8), 6);
  r.data.assign(data, data + size);
  return true;
}

std::vector<BtRecord> btKeep(std::vector<BtRecord> records, int room) {
  std::vector<BtRecord> out;
  for (char kind : { 'L', 'D' }) {
    // one per address, the newest
    std::vector<BtRecord> one;
    for (auto const & r : records) {
      if (r.kind != kind) continue;
      auto same = std::find_if(one.begin(), one.end(), [&](BtRecord const & o) { return !memcmp(o.addr, r.addr, 6); });
      if (same == one.end()) one.push_back(r);
      else if (r.seq > same->seq) *same = r;
    }
    std::stable_sort(one.begin(), one.end(), [](BtRecord const & a, BtRecord const & b) { return a.seq > b.seq; });
    if ((int) one.size() > room) one.resize(room);
    // numbered again: the oldest kept is 1
    for (size_t i = 0; i < one.size(); ++i) {
      BtRecord & r = one[i];
      r.seq = one.size() - i;
      for (int b = 0; b < 4; ++b) r.data[b] = r.seq >> (8 * b) & 0xFF;
      out.push_back(r);
    }
  }
  return out;
}

std::vector<BtRecord> btWithout(std::vector<BtRecord> records, const uint8_t addr[6]) {
  records.erase(std::remove_if(records.begin(), records.end(), [&](BtRecord const & r) { return !memcmp(r.addr, addr, 6); }), records.end());
  return records;
}

std::string btMacText(const uint8_t a[6]) {
  char t[18];
  snprintf(t, sizeof(t), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
  return t;
}

bool btMacParse(std::string const & text, uint8_t addr[6]) {
  if (text.size() != 17) return false;
  for (int i = 0; i < 6; ++i) {
    if (i && text[i * 3 - 1] != ':') return false;
    unsigned v = 0;
    for (int j = 0; j < 2; ++j) {
      char c = text[i * 3 + j];
      int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
      if (d < 0) return false;
      v = v << 4 | d;
    }
    addr[i] = v;
  }
  return true;
}

void btSlots(std::string slot[3], std::vector<BtRecord> const & records, std::vector<std::string> const & keyboards) {
  // the devices, newest first, each address once
  std::vector<BtRecord> sorted = records;
  std::stable_sort(sorted.begin(), sorted.end(), [](BtRecord const & a, BtRecord const & b) { return a.seq > b.seq; });
  std::vector<std::string> all;
  for (auto const & r : sorted) {
    std::string m = btMacText(r.addr);
    if (std::find(all.begin(), all.end(), m) == all.end()) all.push_back(m);
  }
  auto in = [](std::vector<std::string> const & list, std::string const & m) { return std::find(list.begin(), list.end(), m) != list.end(); };
  for (int s = 0; s < 3; ++s) {  // the text as ESPectrum writes it, or freed
    uint8_t a[6];
    slot[s] = btMacParse(slot[s], a) && in(all, btMacText(a)) ? btMacText(a) : "";
  }
  if (slot[2].empty())
    for (auto const & m : all) if (in(keyboards, m)) { slot[2] = m; break; }
  for (int s = 0; s < 2; ++s) {
    if (in(keyboards, slot[s]) || slot[s] == slot[2]) slot[s].clear();
    if (!slot[s].empty()) continue;
    for (auto const & m : all)
      if (!in(keyboards, m) && m != slot[2] && m != slot[0] && m != slot[1]) { slot[s] = m; break; }
  }
}
