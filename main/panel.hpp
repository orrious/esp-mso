#pragma once
#include "battery.hpp"
#include "correction.hpp"
#include "scope.hpp"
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
  char wifi[64]{}, login[13]{};
};
struct Panel {
  enum Action { None, Apply, Halt, StartBnc };
  enum Page { ScopeView, Setup, Network, TriggerMenu, ConfirmBnc };
  unsigned confirmRevision = 0;
  Page page = ScopeView;
  int scale = 0, a = 260, b = 760, drag = 0;
  bool corrected = false, clockCorrected = false;
  bool digital = false, cursors = false, invalid = false;
  float center = 0, division = 1;
  Action input(View &, int x, int y);
  void draw(const View &, uint16_t *);
};
bool panel_poll(View &, Panel::Action &);
