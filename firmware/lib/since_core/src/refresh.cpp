// SPDX-License-Identifier: GPL-3.0-or-later
#include "refresh.h"

namespace since {
namespace {

constexpr uint32_t bit(Field f) { return 1u << static_cast<int>(f); }

bool specialScreen(const ScreenModel& m) {
  return m.kind == ScreenKind::kSetup || m.kind == ScreenKind::kBatteryEmpty || !m.qr.empty();
}

RefreshDecision full(RefreshReason why, uint32_t fields) {
  RefreshDecision d;
  d.mode = RefreshMode::kFull;
  d.reason = why;
  d.fields = fields;
  return d;
}

// --- Binärform für den RTC-Speicher ---------------------------------------------------
constexpr uint8_t kFormatVersion = 1;

uint32_t fnv1a(const uint8_t* p, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) {
    h ^= p[i];
    h *= 16777619u;
  }
  return h;
}

class Writer {
 public:
  Writer(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
  void u8(uint8_t v) {
    if (pos_ + 1 > cap_) { ok_ = false; return; }
    buf_[pos_++] = v;
  }
  void u16(uint16_t v) { u8(static_cast<uint8_t>(v)); u8(static_cast<uint8_t>(v >> 8)); }
  void u32(uint32_t v) { u16(static_cast<uint16_t>(v)); u16(static_cast<uint16_t>(v >> 16)); }
  void i64(int64_t v) {
    const uint64_t u = static_cast<uint64_t>(v);
    u32(static_cast<uint32_t>(u));
    u32(static_cast<uint32_t>(u >> 32));
  }
  void str(const std::string& s) {
    if (s.size() > 0xFFFF) { ok_ = false; return; }
    u16(static_cast<uint16_t>(s.size()));
    for (char c : s) u8(static_cast<uint8_t>(c));
  }
  bool ok() const { return ok_; }
  size_t pos() const { return pos_; }

 private:
  uint8_t* buf_;
  size_t cap_;
  size_t pos_ = 0;
  bool ok_ = true;
};

class Reader {
 public:
  Reader(const uint8_t* buf, size_t len) : buf_(buf), len_(len) {}
  uint8_t u8() {
    if (pos_ + 1 > len_) { ok_ = false; return 0; }
    return buf_[pos_++];
  }
  uint16_t u16() {
    const uint16_t lo = u8();
    return static_cast<uint16_t>(lo | (u8() << 8));
  }
  uint32_t u32() {
    const uint32_t lo = u16();
    return lo | (static_cast<uint32_t>(u16()) << 16);
  }
  int64_t i64() {
    const uint64_t lo = u32();
    return static_cast<int64_t>(lo | (static_cast<uint64_t>(u32()) << 32));
  }
  std::string str() {
    const uint16_t n = u16();
    if (!ok_ || pos_ + n > len_) { ok_ = false; return std::string(); }
    std::string s(reinterpret_cast<const char*>(buf_ + pos_), n);
    pos_ += n;
    return s;
  }
  bool ok() const { return ok_; }
  size_t pos() const { return pos_; }

 private:
  const uint8_t* buf_;
  size_t len_;
  size_t pos_ = 0;
  bool ok_ = true;
};

}  // namespace

const char* refreshReasonName(RefreshReason r) {
  switch (r) {
    case RefreshReason::kPartial: return "partial";
    case RefreshReason::kUnknownContent: return "unknown_content";
    case RefreshReason::kForced: return "forced";
    case RefreshReason::kSpecialScreen: return "special_screen";
    case RefreshReason::kBatteryCritical: return "battery_critical";
    case RefreshReason::kKindChange: return "kind_change";
    case RefreshReason::kClock: return "clock";
    case RefreshReason::kPartialLimit: return "partial_limit";
    case RefreshReason::kMaxAge: return "max_age";
    case RefreshReason::kNightly: return "nightly";
    case RefreshReason::kNoChange: return "no_change";
    case RefreshReason::kPartialDisallowed: return "partial_disallowed";
  }
  return "?";
}

Rect unite(const Rect& a, const Rect& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  const int x0 = a.x < b.x ? a.x : b.x;
  const int y0 = a.y < b.y ? a.y : b.y;
  const int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
  const int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
  return Rect{x0, y0, x1 - x0, y1 - y0};
}

uint32_t changedFields(const ScreenModel& a, const ScreenModel& b) {
  uint32_t m = 0;
  if (a.title != b.title) m |= bit(Field::kTitle);
  if (a.subtitle != b.subtitle) m |= bit(Field::kSubtitle);
  if (a.headline != b.headline) m |= bit(Field::kHeadline);
  if (a.line1 != b.line1) m |= bit(Field::kLine1);
  if (a.line2 != b.line2) m |= bit(Field::kLine2);
  if (a.banner != b.banner) m |= bit(Field::kBanner);
  if (a.qr != b.qr) m |= bit(Field::kQr);
  // Das Symbol zeigt den genauen Füllstand, nicht nur die 20-%-Stufe des Fingerprints.
  if (a.batteryPercent != b.batteryPercent || a.batteryWarning != b.batteryWarning)
    m |= bit(Field::kBattery);
  if (a.kind != b.kind) m |= bit(Field::kStatic);
  return m;
}

Rect alignToController(const Rect& r) {
  if (r.empty()) return Rect{};
  int x0 = r.x < 0 ? 0 : r.x;
  int y0 = r.y < 0 ? 0 : r.y;
  int x1 = r.x + r.w > kRefreshWidth ? kRefreshWidth : r.x + r.w;
  int y1 = r.y + r.h > kRefreshHeight ? kRefreshHeight : r.y + r.h;
  if (x1 <= x0 || y1 <= y0) return Rect{};
  x0 -= x0 % kRefreshAlignX;
  x1 = (x1 + kRefreshAlignX - 1) / kRefreshAlignX * kRefreshAlignX;
  if (x1 > kRefreshWidth) x1 = kRefreshWidth;
  return Rect{x0, y0, x1 - x0, y1 - y0};
}

RefreshDecision decideRefresh(const RefreshInputs& in) {
  const RefreshState& s = in.state;
  if (!s.valid) return full(RefreshReason::kUnknownContent, 0);
  const uint32_t fields = changedFields(s.shown, in.next);
  if (in.force) return full(RefreshReason::kForced, fields);
  if (specialScreen(in.next) || specialScreen(s.shown))
    return full(RefreshReason::kSpecialScreen, fields);
  if (in.battery == BatteryLevel::kCritical) return full(RefreshReason::kBatteryCritical, fields);
  if (in.next.kind != s.shown.kind) return full(RefreshReason::kKindChange, fields);
  if (s.lastFullUtc == 0 || in.nowUtc < s.lastFullUtc) return full(RefreshReason::kClock, fields);
  if (s.partialsSinceFull >= kMaxPartials) return full(RefreshReason::kPartialLimit, fields);
  const Epoch age = in.nowUtc - s.lastFullUtc;
  if (age >= kMaxFullAgeS - kFullAgeSlackS) return full(RefreshReason::kMaxAge, fields);
  const int sinceNightly = in.localSecondOfDay - kNightlyHour * 3600;
  if (s.partialsSinceFull > 0 && sinceNightly >= 0 && age > sinceNightly)
    return full(RefreshReason::kNightly, fields);
  if (fields == 0) return full(RefreshReason::kNoChange, fields);
  if (!in.allowPartial) return full(RefreshReason::kPartialDisallowed, fields);

  Rect dirty;
  if (in.layout == nullptr) {
    dirty = Rect{0, 0, kRefreshWidth, kRefreshHeight};
  } else {
    FieldRects before, after;
    in.layout(s.shown, &before);
    in.layout(in.next, &after);
    for (int i = 0; i < static_cast<int>(Field::kCount); ++i) {
      if ((fields & (1u << i)) == 0) continue;
      dirty = unite(dirty, unite(before.r[i], after.r[i]));
    }
    if (dirty.empty()) dirty = Rect{0, 0, kRefreshWidth, kRefreshHeight};
  }
  dirty = Rect{dirty.x - kRefreshPadding, dirty.y - kRefreshPadding,
               dirty.w + 2 * kRefreshPadding, dirty.h + 2 * kRefreshPadding};

  RefreshDecision d;
  d.mode = RefreshMode::kPartial;
  d.reason = RefreshReason::kPartial;
  d.window = alignToController(dirty);
  d.fields = fields;
  return d;
}

RefreshState afterRefresh(const RefreshState& before, const ScreenModel& drawn, RefreshMode mode,
                          Epoch nowUtc) {
  RefreshState s = before;
  s.valid = true;
  s.shown = drawn;
  if (mode == RefreshMode::kFull) {
    s.partialsSinceFull = 0;
    s.lastFullUtc = nowUtc;
  } else if (s.partialsSinceFull < 0xFFFF) {
    ++s.partialsSinceFull;
  }
  return s;
}

size_t encodeRefreshState(const RefreshState& s, uint8_t* buf, size_t cap) {
  if (buf == nullptr || cap < 5) return 0;
  Writer w(buf, cap - 4);  // Platz für die Prüfsumme am Ende
  w.u8(kFormatVersion);
  w.u8(s.valid ? 1 : 0);
  w.u16(s.partialsSinceFull);
  w.i64(s.lastFullUtc);
  const ScreenModel& m = s.shown;
  w.u8(static_cast<uint8_t>(m.kind));
  w.str(m.title);
  w.str(m.subtitle);
  w.str(m.headline);
  w.str(m.line1);
  w.str(m.line2);
  w.str(m.banner);
  w.str(m.qr);
  w.u16(static_cast<uint16_t>(static_cast<int16_t>(m.batteryPercent)));
  w.u8(m.batteryWarning ? 1 : 0);
  if (!w.ok()) return 0;
  const size_t n = w.pos();
  const uint32_t sum = fnv1a(buf, n);
  for (int i = 0; i < 4; ++i) buf[n + i] = static_cast<uint8_t>(sum >> (8 * i));
  return n + 4;
}

bool decodeRefreshState(const uint8_t* buf, size_t len, RefreshState* out) {
  if (out == nullptr) return false;
  *out = RefreshState();
  if (buf == nullptr || len < 5) return false;
  const size_t n = len - 4;
  uint32_t sum = 0;
  for (int i = 0; i < 4; ++i) sum |= static_cast<uint32_t>(buf[n + i]) << (8 * i);
  if (sum != fnv1a(buf, n)) return false;
  Reader r(buf, n);
  if (r.u8() != kFormatVersion) return false;
  RefreshState s;
  s.valid = r.u8() == 1;
  s.partialsSinceFull = r.u16();
  s.lastFullUtc = r.i64();
  const uint8_t kind = r.u8();
  if (kind > static_cast<uint8_t>(ScreenKind::kWelcome)) return false;
  s.shown.kind = static_cast<ScreenKind>(kind);
  s.shown.title = r.str();
  s.shown.subtitle = r.str();
  s.shown.headline = r.str();
  s.shown.line1 = r.str();
  s.shown.line2 = r.str();
  s.shown.banner = r.str();
  s.shown.qr = r.str();
  s.shown.batteryPercent = static_cast<int16_t>(r.u16());
  s.shown.batteryWarning = r.u8() == 1;
  if (!r.ok() || r.pos() != n) return false;
  *out = s;
  return true;
}

}  // namespace since
