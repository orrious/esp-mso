#include "panel.hpp"
#include "font.inc"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
namespace {
using Color = uint16_t;
constexpr Color bg = 0x0863, card = 0x1126, grid = 0x19ca, axis = 0x334e,
                white = 0xefbf, muted = 0x971b, yellow = 0xff28, mint = 0x3f78,
                blue = 0x563f, red = 0xfb90, orange = 0xfd07, active = 0x12ee;
constexpr float scales[] = {0, .01, .02, .05, .1, .2, .5, 1, 2, 5, 10};
constexpr const char *sources[] = {"Edge",  "Pulse >=", "Pulse <",
                                   "Logic", "I2C",      "SPI"};
constexpr int left = 80, top = 68, span = 536, bottom = top + 264;
constexpr int lane = 16;

int height(bool digital) { return digital ? 128 : bottom - top; }
int px(int sample) { return left + (sample * span + 511) / 1023; }
float volts(const Frame &f, int i) { return f.count(i) * f.scale - f.shift; }
struct Canvas {
  Color *buf;
  void box(int x, int y, int w, int h, Color c) {
    int a = std::max(x, 0), b = std::min(x + w, 800);
    if (a >= b)
      return;
    for (int r = std::max(0, y); r < std::min(480, y + h); ++r)
      std::fill(buf + r * 800 + a, buf + r * 800 + b, c);
  }
  void label(int x, int y, Color c, const char *fmt, ...) {
    char s[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    int width = 0;
    for (unsigned char ch : s) {
      if (!ch)
        break;
      if (ch >= 32 && ch <= 126)
        width += glyph[ch - 32][0];
    }
    x -= width / 2;
    for (unsigned char ch : s) {
      if (!ch)
        break;
      if (ch < 32 || ch > 126)
        continue;
      auto g = glyph[ch - 32];
      if (x >= 0 && x + 16 <= 800 && y >= 10 && y <= 470) {
        for (int i = 0; i < 320; i++) {
          int t = (g[1 + i / 4] >> (2 * (i % 4))) & 3;
          if (!t)
            continue;
          auto &p = buf[(y - 10 + i / 16) * 800 + x + i % 16];
          auto mix = [&](int mask) {
            return (((p & mask) * (3 - t) + (c & mask) * t) / 3) & mask;
          };
          p = t == 3 ? c : mix(31) | mix(2016) | mix(63488);
        }
      }
      x += g[0];
    }
  }
  void button(int x, int y, int w, int h, const char *title,
              Color color = white, bool selected = false) {
    box(x + 3, y + 3, w - 6, h - 6, selected ? active : card);
    label(x + w / 2, y + h / 2, color, "%s", title);
  }
};
struct Stats {
  float lo, hi, rms, hz = 0, duty = 0;
  bool clip = false;
  explicit Stats(const Frame &f) {
    lo = hi = volts(f, 0);
    float sum = 0;
    for (int i = 0; i < 1024; i++) {
      float v = volts(f, i);
      sum += v * v;
      lo = std::min(lo, v);
      hi = std::max(hi, v);
      clip |= f.count(i) <= -511 || f.count(i) >= 512;
    }
    rms = sqrtf(sum / 1024);
    if (clip || hi - lo < 8 * f.scale)
      return;
    float mid = (hi + lo) / 2, hyst = .15f * (hi - lo);
    int first = -1, last = -1, fall = -1, high = 0, n = 0, shortest = 1024,
        longest = 0;
    bool armed = false, above = false;
    for (int i = 0; i < 1024; i++) {
      float v = volts(f, i);
      if (v <= mid - hyst)
        armed = true;
      if (armed && v >= mid + hyst) {
        int j = i;
        while (j > 0 && volts(f, j - 1) >= mid)
          --j;
        if (last >= 0) {
          if (fall <= last)
            return;
          shortest = std::min(shortest, j - last);
          longest = std::max(longest, j - last);
          high += fall - last;
          n++;
        } else
          first = j;
        last = j;
        above = true;
        armed = false;
      }
      if (above && v <= mid - hyst) {
        fall = i;
        while (fall > 0 && volts(f, fall - 1) < mid)
          --fall;
        above = false;
      }
    }
    if (n >= 2 && shortest >= 8 && longest <= shortest * 1.1f) {
      hz = 2e8f * n / div_us_half(f.settings.rate) / (last - first);
      duty = 100.f * high / (last - first);
    }
  }
};
const char *timeStr(double us) {
  static char buf[24];
  snprintf(buf, sizeof buf, "%.4g %s",
           us >= 1e6    ? us / 1e6
           : us >= 1000 ? us / 1000
           : us >= 1    ? us
                        : us * 1000,
           us >= 1e6    ? "s"
           : us >= 1000 ? "ms"
           : us >= 1    ? "us"
                        : "ns");
  return buf;
}
} // namespace
namespace {
char wifiKey(int index, bool symbols, bool upper) {
  static constexpr char letters[] = "1234567890"
                                    "qwertyuiop"
                                    "asdfghjkl-"
                                    "zxcvbnm._@";
  static constexpr char marks[] = "!@#$%^&*()"
                                  "-_=+[]{}\\|"
                                  ";:'\",.<>/?"
                                  "~\x60"
                                  "12345678";
  static_assert(sizeof letters == 41 && sizeof marks == 41);
  char k = (symbols ? marks : letters)[index];
  return upper && k >= 'a' && k <= 'z' ? k - 'a' + 'A' : k;
}
// Keep the original bytes for joining. The panel font covers printable ASCII.
void wifiName(char (&out)[33], const char *raw) {
  for (int i = 0; i < 32 && raw[i]; ++i)
    out[i] = raw[i] >= 32 && raw[i] <= 126 ? raw[i] : '?';
}
void drawWifi(Canvas &c, const Panel &p) {
  c.button(0, 0, 130, 56, "Back", blue);
  c.button(680, 0, 120, 56, "Stop", red);
  if (p.page == Panel::ForgetConfirm) {
    c.label(400, 140, white, "Forget the saved network?");
    c.label(400, 190, muted,
            "This removes the saved password and selects AP mode.");
    c.button(70, 280, 320, 86, "Cancel");
    c.button(410, 280, 320, 86, "Forget network", red);
    return;
  }
  if (p.page == Panel::Networks) {
    c.label(400, 28, white, "Wi-Fi    /    2.4 GHz Personal");
    const auto &s = p.scan;
    if (p.saveError)
      c.label(400, 78, red, "Could not save Wi-Fi settings. Try again.");
    else if (s.busy)
      c.label(400, 78, blue, "Scanning for networks...");
    else if (s.failed)
      c.label(400, 78, yellow, "Scan failed. Tap Rescan to retry.");
    else if (!s.count)
      c.label(400, 78, yellow,
              "No supported networks found. Try Rescan or Other.");
    else
      c.label(400, 78, muted, "Select a network    /    %d - %d of %d",
              p.first + 1, std::min(p.first + 5, s.count), s.count);
    for (int i = 0; i < 5 && p.first + i < s.count; ++i) {
      const auto &e = s.rows[p.first + i];
      char name[33]{};
      wifiName(name, e.ssid);
      int y = 100 + i * 60;
      c.box(4, y + 3, 792, 54, card);
      c.label(270, y + 30, white, "%s", name);
      c.label(590, y + 30, blue, "%s", e.wpa3 ? "WPA3" : "WPA2");
      c.label(715, y + 30, e.rssi >= -70 ? mint : yellow, "%d dBm", e.rssi);
    }
    c.button(0, 400, 135, 80, "Previous", p.first ? white : muted);
    c.button(135, 400, 125, 80, "Next", p.first + 5 < s.count ? white : muted);
    c.button(260, 400, 180, 80, "Rescan", s.busy ? muted : blue);
    c.button(440, 400, 180, 80, "Other...", mint);
    c.button(620, 400, 180, 80, "Forget", red);
    return;
  }
  char name[33]{};
  wifiName(name, p.draft.ssid);
  c.label(400, 28, blue, "%s",
          p.editingLogin
              ? (p.saveError      ? "Save failed. Try again."
                 : p.replaceLogin ? "LAN login  /  scope  /  Type to replace"
                                  : "LAN login  /  scope")
          : p.naming ? "Enter network name"
                     : name);
  const char *text = p.naming ? p.draft.ssid : p.draft.key;
  int len = strlen(text);
  char visible[33]{};
  int shown = std::min(p.editingLogin ? 32 : 28, len);
  if (p.naming || p.reveal)
    memcpy(visible, text + len - shown, shown);
  else
    memset(visible, '*', shown);
  c.box(4, 60, 480, 56, card);
  c.label(244, 88, len ? white : muted, "%s",
          len              ? visible
          : p.naming       ? "SSID"
          : p.editingLogin ? "LAN password"
                           : "Wi-Fi password");
  c.label(568, 88, muted, "%d / %d", len,
          (p.editingLogin || p.naming) ? 32 : 63);
  if (!p.naming)
    c.button(650, 56, 150, 64, p.reveal ? "Hide" : "Show", blue);
  for (int i = 0; i < 40; i++) {
    char key[] = {wifiKey(i, p.symbols, p.uppercase), 0};
    c.button(i % 10 * 80, 120 + i / 10 * 70, 80, 70, key);
  }
  c.button(0, 400, 135, 80, p.symbols ? "ABC" : "#+=", blue, p.symbols);
  c.button(135, 400, 125, 80, "Shift", p.symbols ? muted : blue, p.uppercase);
  c.button(260, 400, 180, 80, "Space");
  c.button(440, 400, 180, 80, "Delete", yellow);
  bool ready = p.editingLogin ? !p.replaceLogin && validLogin(text)
               : p.naming     ? len > 0
                              : p.draft.valid();
  c.button(620, 400, 180, 80,
           p.replaceLogin            ? "Current"
           : p.editingLogin && ready ? "Save"
           : p.naming                ? "Next"
           : ready                   ? "Save & join"
                                     : "8+ chars",
           ready ? mint : muted, ready);
}
} // namespace
void Panel::clearEntry() {
  draft = {};
  editingLogin = replaceLogin = loginSaved = uppercase = symbols = reveal =
      naming = saveError = false;
}
Panel::Action Panel::wifiInput(int x, int y) {
  if (y < 56) {
    if (x >= 680) {
      clearEntry();
      page = ScopeView;
      return Halt;
    }
    if (x < 130) {
      page = page == Networks || editingLogin ? Network : Networks;
      clearEntry();
    }
    return None;
  }
  if (page == ForgetConfirm) {
    if (y >= 280 && y < 366) {
      if (x >= 70 && x < 390)
        page = Networks;
      if (x >= 410 && x < 730) {
        clearEntry();
        return Forget;
      }
    }
    return None;
  }
  if (page == Networks) {
    if (y >= 400) {
      if (x < 135)
        first = std::max(0, first - 5);
      else if (x < 260) {
        if (first + 5 < scan.count)
          first += 5;
      } else if (x < 440) {
        if (!scan.busy) {
          first = 0;
          saveError = false;
          return Scan;
        }
      } else if (x < 620) {
        clearEntry();
        page = Keyboard;
        naming = true;
      } else
        page = ForgetConfirm;
    } else if (y >= 100 && !scan.busy) {
      int index = first + (y - 100) / 60;
      if (index < scan.count) {
        clearEntry();
        strcpy(draft.ssid, scan.rows[index].ssid);
        page = Keyboard;
      }
    }
    return None;
  }
  char *text = naming ? draft.ssid : draft.key;
  size_t len = strlen(text), limit = naming || editingLogin ? 32 : 63;
  if (y < 120) {
    if (!naming && x >= 650)
      reveal = !reveal;
    return None;
  }
  if (replaceLogin && (y < 400 || (x >= 260 && x < 620))) {
    replaceLogin = reveal = false;
    memset(draft.key, 0, sizeof draft.key);
    len = 0;
  }
  if (y < 400) {
    if (len < limit)
      text[len] = wifiKey((y - 120) / 70 * 10 + x / 80, symbols, uppercase);
  } else if (x < 135) {
    symbols = !symbols;
    uppercase = false;
  } else if (x < 260) {
    if (!symbols)
      uppercase = !uppercase;
  } else if (x < 440) {
    if (len < limit)
      text[len] = ' ';
  } else if (x < 620) {
    if (len)
      text[len - 1] = 0;
  } else if (naming) {
    if (len)
      naming = symbols = uppercase = false;
  } else if (editingLogin) {
    if (!replaceLogin && validLogin(text))
      return SaveLogin;
  } else if (draft.valid())
    return Join;
  return None;
}

Panel::Action Panel::input(View &v, int x, int y) {
  auto s = v.settings;
  Correction fit = corrected ? v.profile : Correction{};
  invalid = false;
  loginSaved = false;
  // Capture the gesture before hit-testing toolbar buttons, even off the grid.
  if (page == ScopeView &&
      (drag == 3 || (!drag && x < left && y >= 56 &&
                     abs(y - (top + zeroRow * height(digital) / 8)) <= 20))) {
    drag = 3;
    int row = std::clamp(int(lroundf(8.f * (y - top) / height(digital))), 0, 8);
    if (row != zeroRow && !scale) {
      for (scale = 1; scale < 10 && scales[scale] < division; scale++) {
      }
    }
    zeroRow = row;
    return None;
  }
  if (page == Networks || page == Keyboard || page == ForgetConfirm)
    return wifiInput(x, y);
  if (y < 56) {
    if (x >= 310 && x < 460) {
      if (s.output) {
        page = ScopeView;
        return Halt;
      }
      confirmRevision = v.revision;
      page = ConfirmBnc;
      return None;
    }
    if (x < 310) {
      page = page == Network ? ScopeView : Network;
      return None;
    }
    if (x >= 680) {
      page = ScopeView;
      return Halt;
    }
    v.run = x < 570 ? Running : Single;
    page = ScopeView;
  } else if (page == ConfirmBnc) {
    if (y < 375 || y >= 455)
      return None;
    if (x >= 60 && x < 380)
      page = ScopeView;
    if (x < 420 || x >= 740 || !v.connected || s.output ||
        v.revision != confirmRevision)
      return None;
    page = ScopeView;
    scale = 0;
    zeroRow = 4;
    digital = cursors = false;
    v.settings = Settings{};
    v.settings.rate = 9;
    v.settings.mv = 1500;
    v.settings.output = Bnc;
    v.run = Running;
    return StartBnc;
  } else if (page == Network) {
    if (y >= 62 && y < 128) {
      if (x < 260)
        return v.client ? UseAP : None;
      if (x < 520 && v.ssid[0])
        return v.client ? None : UseClient;
      clearEntry();
      first = 0;
      page = Networks;
      return Scan;
    }
    if (y >= 220 && y < 296 && x < 370)
      return ToggleBattery;
    if (y >= 400 && x >= 260 && x < 520) {
      clearEntry();
      page = Keyboard;
      editingLogin = true;
      replaceLogin = v.login[0];
      strcpy(draft.key, v.login);
      return None;
    }
    if (y >= 400 && x >= 520) {
      page = Setup;
      return None;
    }
    if (y >= 302 && y < 388) {
      if (x < 400 && v.profile.hasVoltage) {
        corrected = !corrected;
        scale = 0;
      }
      if (x >= 400 && v.profile.hasClock)
        clockCorrected = !clockCorrected;
      return None;
    }
    if (y >= 400)
      page = ScopeView;
    return None;
  } else if (page != ScopeView) {
    if (y >= 400) {
      page = ScopeView;
      return None;
    }
    if (y < 100 || y >= 380)
      return None;
    int row = (y - 100) / 70, dir = x < 400 ? -1 : 1;
    if (page == Setup) {
      switch (row) {
      case 0:
        s.probe = 11 - s.probe;
        s.mv = s.offset = 0;
        scale = 0;
        break;
      case 1:
        s.ac ^= 1;
        break;
      case 2:
        s.family = (s.family + dir + 6) % 6;
        break;
      case 3:
        s.offset += dir * s.probe * 50;
        break;
      }
    } else {
      switch (row) {
      case 0:
        s.source = (s.source + dir + 6) % 6;
        if (s.source == Logic && (s.mask & 255) == 255) {
          s.mask = 0xfffffffe;
          s.word = 1;
        }
        break;
      case 1:
        s.position = std::clamp(s.position + dir * 50, 0, 1000);
        break;
      case 2:
        if (s.source == SPI)
          s.mode = (s.mode + dir + 4) % 4;
        else if (s.source <= PulseLT)
          s.width =
              std::clamp(s.width + dir * (abs(x - 400) > 220 ? 10 : 1), 4, 255);
        else
          return None;
        break;
      case 3:
        if (s.source < Logic) {
          s.mv = 0;
          break;
        }
        {
          unsigned bit = 1u << (7 - x / 100);
          if (s.mask & bit) {
            s.mask &= ~bit;
            s.word &= ~bit;
          } else if (!(s.word & bit))
            s.word |= bit;
          else
            s.mask |= bit;
        }
        break;
      }
    }
  } else if (y >= 420) {
    switch (x / 160) {
    case 0:
      page = Setup;
      break;
    case 1:
      page = TriggerMenu;
      break;
    case 2:
      digital = !digital;
      break;
    case 3:
      cursors = !cursors;
      break;
    case 4:
      scale = 0;
      zeroRow = 4;
      cursors = false;
      break;
    }
    return None;
  } else if (x >= 628 && !drag) {
    int dir = x < 714 ? -1 : 1;
    switch ((y - 56) / 60) {
    case 0:
      s.rate = std::clamp(s.rate + dir, 0, 19);
      break;
    case 1:
      if (!scale) {
        for (scale = 1; scale < 10 && scales[scale] < division; scale++)
          ;
      }
      scale = std::clamp(scale + dir, 1, 10);
      return None;
    case 2:
      s.mv += dir * std::max(1, int(division * 100 / fit.gain));
      break;
    case 3:
      if (s.source >= I2C)
        return None;
      s.falling ^= 1;
      break;
    case 4:
      s.automatic ^= 1;
      break;
    case 5:
      if (v.frame) {
        Stats stats(*v.frame);
        s.mv = lroundf((stats.lo + stats.hi) * 500);
      } else
        s.mv = 0;
      break;
    default:
      return None;
    }
  } else if (!drag && (x < left || x > left + span || y < top || y > bottom)) {
    return None;
  } else if (cursors) {
    int i = std::clamp(((x - left) * 1023 + span / 2) / span, 0, 1023);
    if (!drag)
      drag = abs(i - a) <= abs(i - b) ? 1 : 2;
    (drag == 1 ? a : b) = i;
    return None;
  } else if (y >= top && y <= top + height(digital) && s.source < Logic) {
    s.mv = lroundf(
        1000 *
        fit.factory((zeroRow - 4) * division +
                    division * 8 * (.5f - float(y - top) / height(digital))));
  } else
    return None;
  s.output = Passive;
  if (trigger(s, v.cal) < 0) {
    invalid = true;
    return None;
  }
  v.settings = s;
  if (v.run == Stopped)
    v.run = Single;
  return Apply;
}
void Panel::draw(const View &v, Color *fb) {
  Canvas c{fb};
  c.box(0, 0, 800, 480, bg);
  if (page == Networks || page == Keyboard || page == ForgetConfirm) {
    drawWifi(c, *this);
    return;
  }
  auto s = v.settings;
  auto f = v.frame;
  const Correction fit = corrected ? v.profile : Correction{};
  const float clockRatio = 1 + (clockCorrected ? v.profile.ppm : 0) * 1e-6f;
  // Keep the USB capture immutable. Only the rendered copy uses probe
  // correction.
  static Frame displayed;
  if (f && corrected && v.profile.hasVoltage) {
    displayed = *f;
    displayed.scale *= fit.gain;
    displayed.shift = (displayed.shift + fit.offset) * fit.gain;
    f = &displayed;
  }
  c.box(0, 0, 458, 54, card);
  // A gear identifies the existing header touch target.
  for (int i = 0; i < 8; ++i) {
    float angle = i * 0.78539816f;
    c.box(13 + int(roundf(8 * cosf(angle))), 12 + int(roundf(8 * sinf(angle))),
          5, 5, blue);
  }
  c.box(9, 8, 13, 13, blue);
  c.box(13, 12, 5, 5, card);
  c.label(79, 14, blue, "Settings");
  const Battery bat = v.battery;
  Color ink = !bat.mv             ? muted
              : bat.percent <= 15 ? red
              : bat.percent <= 30 ? yellow
                                  : mint;
  if (v.batteryEnabled) {
    c.box(14, 31, 37, 18, ink);
    c.box(51, 36, 4, 8, ink);
    c.box(16, 33, 33, 14, card);
    if (bat.mv) {
      c.box(18, 35, (29 * bat.percent + 50) / 100, 10, ink);
      c.label(91, 40, ink, "~%u%%", bat.percent);
    } else
      c.label(91, 40, muted, "--%%");
  }
  c.label(216, 27, invalid || !v.touch ? red : mint, "%s",
          invalid            ? "OUT OF RANGE"
          : !v.touch         ? "NO TOUCH"
          : s.output         ? "DRIVING"
          : v.run == Stopped ? "STOPPED"
                             : v.state);
  c.button(310, 0, 150, 56, s.output ? "Stop OUT" : "OUT 1 kHz",
           s.output ? red : yellow, s.output);
  c.button(460, 0, 110, 56, "Run", mint, v.run == Running);
  c.button(570, 0, 110, 56, "Single", white, v.run == Single);
  c.button(680, 0, 120, 56, "Stop", red, v.run == Stopped);
  if (page == ConfirmBnc) {
    c.label(400, 106, yellow, "OUT BNC    /    1 kHz square wave");
    c.label(400, 159, white,
            "Connect only the 10x probe to OUT center and ground.");
    c.label(400, 191, white,
            "Disconnect all other loads, sources and logic leads.");
    c.label(
        400, 243, muted,
        "Replaces the generator buffer and selects the 3.3 V logic family.");
    c.label(400, 274, muted,
            "500 us/div    /    1.5 V rising    /    24 cycles per capture");
    bool ready = v.connected && !s.output && confirmRevision == v.revision;
    c.label(400, 329, ready ? mint : red, "%s",
            !v.connected ? "Connect the MSO-19 first"
            : !ready     ? "Settings changed. Cancel and reopen OUT."
                         : "Stops after 3 minutes or when you tap Stop OUT.");
    c.button(60, 375, 320, 80, "Cancel");
    c.button(420, 375, 320, 80, ready ? "Start 1 kHz OUT" : "Unavailable",
             ready ? yellow : muted, ready);
    return;
  }
  if (page == Network) {
    c.button(0, 62, 260, 66, "Access point", v.client ? white : mint,
             !v.client);
    c.button(260, 62, 260, 66, "Client", v.client ? mint : white, v.client);
    c.button(520, 62, 280, 66, "Scan networks", blue);
    char name[33]{};
    wifiName(name, v.ssid);
    if (v.client) {
      c.label(400, 146, blue, "Client    /    %s", name);
      c.label(400, 176, v.wifi[0] == 'h' ? mint : yellow, "%s", v.wifi);
      c.label(400, 205, muted,
              "User   scope    /    Tap LAN login for password");
    } else {
      c.label(400, 146, blue, "ESP-MSO    /    http://192.168.4.1");
      c.label(400, 176, white, "AP password    %s", v.key);
      if (v.ssid[0])
        c.label(400, 205, muted, "Client reconnects to    %s", name);
      else
        c.label(400, 205, muted,
                "Client scans for networks. Scanning pauses the AP.");
    }
    c.box(8, 224, 350, 67, card);
    c.box(25, 243, 28, 28, v.batteryEnabled ? mint : muted);
    c.box(28, 246, 22, 22, card);
    if (v.batteryEnabled)
      c.label(39, 257, mint, "X");
    c.label(200, 257, white, "Battery installed");
    if (saveError)
      c.label(580, 241, red, "Could not save setting");
    else if (!v.batteryEnabled)
      c.label(580, 241, muted, "Battery monitor off");
    else if (bat.mv)
      c.label(580, 241, ink, "%.2f V    /    ~%u%% estimated", bat.mv * .001,
              bat.percent);
    else
      c.label(580, 241, muted, "Battery unavailable");
    c.label(580, 274, mint, "MSO-19    %s",
            v.cal.serial[0] ? v.cal.serial : "Awaiting USB");
    c.button(0, 302, 400, 86,
             !v.profile.hasVoltage ? "Factory voltage only"
             : corrected           ? "User voltage"
                                   : "Factory voltage",
             yellow, corrected && v.profile.hasVoltage);
    c.button(400, 302, 400, 86,
             !v.profile.hasClock ? "Nominal clock only"
             : clockCorrected    ? "Corrected clock"
                                 : "Nominal clock",
             blue, clockCorrected && v.profile.hasClock);
    c.button(0, 400, 260, 80, "Back to scope");
    c.button(260, 400, 260, 80, loginSaved ? "Login saved" : "LAN login", mint);
    c.button(520, 400, 280, 80, "Input settings", blue);
    return;
  }
  if (page != ScopeView) {
    c.label(400, 78, blue, "%s    /    Changes apply immediately",
            page == Setup ? "INPUTS" : "TRIGGER");
    auto row = [&](int n, const char *name, const char *value) {
      int y = 100 + 70 * n;
      c.button(0, y, 400, 70, "-", blue);
      c.button(400, y, 400, 70, "+", blue);
      c.label(95, y + 35, muted, "%s", name);
      c.label(400, y + 35, white, "%s", value);
    };
    char tmp[40];
    if (page == Setup) {
      row(0, "Probe", s.probe == 10 ? "10x" : "1x");
      row(1, "Coupling", s.ac ? "AC" : "DC");
      const char *family[] = {"1.2 V", "1.5 V", "1.8 V",
                              "2.5 V", "3.0 V", "3.3 / 5 V"};
      row(2, "Logic family", family[s.family]);
      snprintf(tmp, sizeof tmp, "%+.3f V", s.offset * .001);
      row(3, "Offset", tmp);
    } else {
      row(0, "Source", sources[s.source]);
      snprintf(tmp, sizeof tmp, "%d / 1024", s.position);
      row(1, "Position", tmp);
      if (s.source == SPI) {
        snprintf(tmp, sizeof tmp, "%d", s.mode);
        row(2, "SPI mode", tmp);
      } else if (s.source <= PulseLT) {
        snprintf(tmp, sizeof tmp, "%d  ( %s )", s.width,
                 timeStr(s.width * div_us_half(s.rate) / (200. * clockRatio)));
        row(2, "Pulse samples", tmp);
        c.label(710, 275, muted, "Outer: 10");
      } else
        c.label(400, 275, muted,
                "Tap a bit to cycle X, 0, 1    /    low byte, MSB first");
      if (s.source >= Logic) {
        for (int i = 0; i < 8; i++) {
          int bit = 128 >> i;
          c.button(i * 100, 310, 100, 70,
                   s.mask & bit   ? "X"
                   : s.word & bit ? "1"
                                  : "0",
                   mint);
        }
      } else
        c.button(0, 310, 800, 70, "Set threshold to 0 V");
    }
    c.button(0, 400, 800, 80, "Back to scope", blue);
    return;
  }
  int h = height(digital);
  if (!scale && !f) {
    division = s.probe * .1f;
  }
  if (f) {
    Stats m(*f);
    m.hz *= clockRatio;
    if (!scale) {
      // Fit around the fixed reference, including DC and one-sided signals.
      float peak = std::max(fabsf(m.lo), fabsf(m.hi));
      division = scales[10];
      for (int k = 1; k <= 10; k++)
        if (scales[k] >= std::max(peak / 3.75f, f->scale)) {
          division = scales[k];
          break;
        }
    }
    if (cursors) {
      c.label(112, 377, blue, "A  %.3f V", volts(*f, a));
      c.label(300, 377, mint, "B  %.3f V", volts(*f, b));
      c.label(500, 377, white, "dT  %s",
              timeStr(abs(b - a) * div_us_half(s.rate) / (200. * clockRatio)));
      c.label(186, 402, white, "dV  %+.3f V", volts(*f, b) - volts(*f, a));
      c.label(452, 402, muted, "Samples  %d / %d", a, b);
    } else {
      c.label(87, 378, yellow, "%.3g Vpp", m.hi - m.lo);
      c.label(245, 378, white, "%.3g Vrms", m.rms);
      if (m.hz) {
        c.label(395, 378, mint, "%.5g Hz", m.hz);
        c.label(548, 378, white, "%.1f%%", m.duty);
      } else
        c.label(460, 378, muted, "%s",
                m.clip ? "ADC clipped" : "No stable period");
      c.label(164, 402, muted, "%.3g to %.3g V", m.lo, m.hi);
      if (m.hz)
        c.label(485, 402, muted, "T  %s", timeStr(1e6 / m.hz));
    }
  } else
    c.label(315, 388, white, "%s",
            v.run == Stopped ? v.state
            : *v.progress    ? v.progress
                             : v.state);
  if (scale)
    division = scales[scale];
  const float center = (zeroRow - 4) * division;
  const int half = div_us_half(s.rate);
  // Each grid interval spans 100 samples. Use one unit across the axis.
  const char *unit = half < 2        ? "ns"
                     : half < 200    ? "us"
                     : half < 200000 ? "ms"
                                     : "s";
  double tick = half < 2        ? half * 500.
                : half < 200    ? half * .5
                : half < 200000 ? half * .0005
                                : half * .0000005;
  c.label(left / 2, bottom + 18, blue, "%s", unit);
  for (int i = 0; i <= 10; i++) {
    int x = px(i * 100);
    c.box(x, top, 1, bottom - top + 1, i == 5 ? axis : grid);
    c.box(x, bottom + 1, 1, 5, axis);
    c.label(x, bottom + 18, blue, "%g", i * tick);
  }
  for (int i = 0; i <= 8; i++) {
    int y = top + h * i / 8;
    float value = center + (4 - i) * division;
    if (fabsf(value) < .0005f)
      value = 0;
    c.box(left, y, span + 1, 1, i == zeroRow ? blue : grid);
    if (i == zeroRow) {
      c.box(4, y - 11, 65, 22, active);
      c.label(36, y, white, "0 V");
      for (int j = 0; j < 10; ++j)
        c.box(69 + j, y - 9 + j, 1, 19 - 2 * j, blue);
    } else if (!digital || i % 2 == 0) {
      c.box(left - 5, y, 5, 1, axis);
      int digits = division >= 1 ? 0 : division >= .1f ? 1 : 2;

      c.label(37, y, yellow, digits == 2 && value <= -10 ? "%.*fV" : "%.*f V",
              digits, value);
    }
  }
  auto py = [&](float val) {
    return top +
           std::clamp(int(h * (.5f - (val - center) / (division * 8))), 0, h);
  };
  if (s.source < Logic) {
    int y = py(fit.display(s.mv * .001f));
    for (int x = left; x < left + span; x += 12)
      c.box(x, y, 6, 1, orange);
  }
  if (s.position >= 0) {
    int x = px(s.position);
    for (int y = top; y <= bottom; y += 8)
      c.box(x, y, 1, 4, orange);
    c.label(x, top, orange, "T");
  }
  if (f) {
    int prev = py(volts(*f, 0)), bits = f->logic(0);
    for (int i = 0; i < 1024; i++) {
      int x = px(i), y = py(volts(*f, i));
      c.box(x, std::min(y, prev), 2, abs(y - prev) + 2, yellow);
      prev = y;
      if (digital) {
        int d = f->logic(i);
        for (int k = 0; k < 8; k++) {
          int base = top + h + 10 + k * lane;
          bool change = (bits ^ d) & (1 << k);
          c.box(x, base + (change || (d & (1 << k)) ? 0 : 11), 1,
                change ? 12 : 1, mint);
        }
        bits = d;
      }
    }
    if (digital)
      for (int k = 0; k < 8; k++)
        c.label(49, top + h + 15 + k * lane, mint, "D%d", k);
  } else {
    c.box(90, top + h / 2 - 23, 450, 46, card);
    c.label(315, top + h / 2, white, "%s",
            v.run == Stopped ? "Tap Run or Single"
            : !*v.cal.serial ? "Connect MSO-19 to the USB port"
                             : v.state);
  }
  if (cursors)
    for (int i : {0, 1}) {
      int x = px(i ? b : a);
      Color ink = i ? mint : blue;
      c.box(x, top, 2, bottom - top + 1, ink);
      c.box(x - 12, top + 6, 24, 24, ink);
      c.label(x, top + 18, bg, "%s", i ? "B" : "A");
    }
  auto step = [&](int r, const char *name, const char *value, Color ink) {
    int y = 56 + 60 * r;
    c.box(631, y + 3, 166, 54, card);
    c.label(645, y + 30, ink, "-");
    c.label(783, y + 30, ink, "+");
    c.label(714, y + 18, muted, "%s", name);
    c.label(714, y + 40, ink, "%s", value);
  };
  step(0, "Time / div", timeStr(div_us_half(s.rate) * .5), blue);
  char tmp[42];
  snprintf(tmp, sizeof tmp, "%g V", division);
  step(1, scale ? "Volts / div" : "Auto / div", tmp, yellow);
  snprintf(tmp, sizeof tmp, "%.3f V", fit.display(s.mv * .001f));
  step(2, "Threshold", tmp, orange);
  c.button(628, 236, 172, 60,
           s.source >= I2C     ? sources[s.source]
           : s.source == Logic ? (s.falling ? "Leave" : "Enter")
                               : (s.falling ? "Falling" : "Rising"),
           orange);
  c.button(628, 296, 172, 60, s.automatic ? "Auto trigger" : "Normal", white);
  c.button(628, 356, 172, 60, "50% level", orange);
  snprintf(tmp, sizeof tmp, "%dx  /  %s", s.probe, s.ac ? "AC" : "DC");
  c.button(0, 420, 160, 60, tmp, yellow);
  c.button(160, 420, 160, 60, sources[s.source], orange);
  c.button(320, 420, 160, 60, "D0 - D7", mint, digital);
  c.button(480, 420, 160, 60, "Cursors", blue, cursors);
  c.button(640, 420, 160, 60, "Fit volts", white);
}
