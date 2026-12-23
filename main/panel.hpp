#pragma once
#include "battery.hpp"
#include "correction.hpp"
#include "scope.hpp"
#include "wifi_config.hpp"
enum Run { Stopped, Running, Single };
struct View {
  Settings settings;
  Calibration cal;
  Run run;
  const char *state, *progress, *key;
  Battery battery;
  unsigned revision, sequence;
  const Frame *frame;
  bool touch, connected = false;
  Correction profile{};
  char wifi[64]{}, login[33]{}, ssid[33]{};
  bool client = false, batteryEnabled = true;
};
struct Panel {
  enum Action {
    None,
    Apply,
    Halt,
    StartBnc,
    StopBnc,
    Scan,
    Join,
    Forget,
    UseAP,
    SaveLogin,
    ToggleBattery,
    UseClient
  };
  enum Page {
    ScopeView,
    Setup,
    Network,
    TriggerMenu,
    ConfirmBnc,
    Networks,
    Keyboard,
    ForgetConfirm
  };
  WifiScan scan{};
  WifiProfile draft{};
  int first = 0;
  bool uppercase = false, symbols = false, reveal = false, naming = false,
       saveError = false, editingLogin = false, replaceLogin = false,
       loginSaved = false;
  void clearEntry();
  Action wifiInput(int x, int y);
  unsigned confirmRevision = 0;
  Page page = ScopeView;
  int scale = 0, a = 260, b = 760, drag = 0;
  bool corrected = false, clockCorrected = false;
  bool digital = false, cursors = false, invalid = false;
  int zeroRow = 4;
  float division = 1;
  Action input(View &, int x, int y);
  void draw(const View &, uint16_t *);
};
bool panel_poll(View &, Panel::Action &);
