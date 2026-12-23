#include "panel.hpp"
#include <cassert>
#include <cstdio>
int main(int argc, char **argv) {
  static uint16_t buf[800 * 480];
  Frame f{};
  demo(f);
  View v{f.settings, {}, Running, "DEMO", "",  "test",
         {3990, 82}, 1,  1,       &f,     true};
  {
    View test = v;
    Panel q;
    test.profile = {.99f, .08f, -23.1f, true, true};
    q.input(test, 90, 27);
    q.input(test, 160, 339);
    q.input(test, 560, 339);
    assert(q.corrected && q.clockCorrected);
    q.input(test, 130, 446);
    assert(q.page == Panel::ScopeView);
    q.draw(test, buf);
    assert(q.input(test, 340, 200) == Panel::Apply);
    assert(test.settings.mv == 80);
  }
  Panel p;
  p.draw(v, buf);
  if (argc > 1) {
    auto out = fopen(argv[1], "wb");
    assert(out);
    fprintf(out, "P6\n800 480\n255\n");
    for (auto pixel : buf) {
      fputc(pixel >> 11 << 3, out);
      fputc(((pixel >> 5) & 63) << 2, out);
      fputc((pixel & 31) << 3, out);
    }
    fclose(out);
  }
  {
    View test = v;
    Panel q;
    assert(q.input(test, 382, 29) == Panel::None &&
           q.page == Panel::ConfirmBnc);
    assert(q.input(test, 530, 406) == Panel::None && !test.settings.output);
    test.connected = true;
    test.revision++;
    assert(q.input(test, 530, 406) == Panel::None && !test.settings.output);
    assert(q.input(test, 185, 412) == Panel::None &&
           q.page == Panel::ScopeView);
    test.settings.probe = 1;
    test.settings.ac = 1;
    test.settings.source = Logic;
    q.scale = 3;
    q.zeroRow = 6;
    test.run = Stopped;
    auto before = test.settings;
    q.cursors = q.digital = true;
    assert(q.input(test, 365, 27) == Panel::None && !test.settings.output);
    q.draw(test, buf);
    assert(q.input(test, 530, 406) == Panel::StartBnc);
    assert(test.settings == before && test.run == Stopped && q.scale == 3 &&
           q.zeroRow == 6 && q.digital && q.cursors);
    test.settings.output = Bnc;
    assert(q.input(test, 510, 29) == Panel::Apply &&
           test.settings.output == Bnc);
    assert(q.input(test, 720, 320) == Panel::Apply && !test.settings.automatic);
    assert(q.input(test, 730, 72) == Panel::Apply &&
           test.settings.output == Bnc);
    assert(q.input(test, 720, 210) == Panel::Apply &&
           test.settings.output == Bnc);
    assert(q.input(test, 590, 26) == Panel::Apply && test.run == Single);
    assert(q.input(test, 750, 26) == Panel::Halt);
    assert(q.input(test, 386, 26) == Panel::StopBnc);
    assert(q.scale == 3 && q.zeroRow == 6 && q.digital && q.cursors);
  }
  {
    Panel z;
    View t = v;
    auto original = t.settings;
    z.draw(t, buf);
    assert(z.zeroRow == 4);
    Frame shifted = f;
    shifted.shift += 3.3f;
    t.frame = &shifted;
    z.draw(t, buf);
    assert(z.zeroRow == 4);
    z.cursors = true;
    assert(z.input(t, 30, 200) == Panel::None && z.drag == 3);
    assert(z.input(t, 300, 266) == Panel::None && z.zeroRow == 6 && z.scale);
    assert(z.input(t, 750, 475) == Panel::None && z.zeroRow == 8);
    assert(z.input(t, 750, 12) == Panel::None && z.zeroRow == 0);
    z.input(t, 35, 266);
    z.drag = 0;
    z.draw(t, buf);
    assert(z.zeroRow == 6 && t.settings == original && z.a == 260 &&
           z.b == 760);
    z.cursors = false;
    assert(z.input(t, 300, 266) == Panel::Apply && t.settings.mv == 0);
    z.digital = true;
    z.draw(t, buf);
    assert(z.input(t, 300, 164) == Panel::Apply && t.settings.mv == 0);
    z.input(t, 700, 440);
    assert(z.zeroRow == 4 && !z.scale);
  }
  {
    Panel axes;
    View test = v;
    for (int rate = 0; rate < 20; rate++) {
      test.settings.rate = rate;
      for (bool mixed : {true, false}) {
        axes.digital = mixed;
        axes.draw(test, buf);
        assert(axes.input(test, 30, 100) == Panel::None);
        assert(axes.input(test, 300, 350) == Panel::None);
        assert(axes.input(test, 342, mixed ? 132 : 200) == Panel::Apply);
        assert(test.settings.mv == 0);
      }
    }
    axes.cursors = true;
    axes.input(test, 80, 100);
    assert(axes.a == 0);
    axes.input(test, 616, 100);
    assert(axes.a == 1023);
  }
  assert(p.input(v, 400, 450) == Panel::None && p.digital);
  p.input(v, 530, 450);
  assert(p.cursors);
  p.input(v, 80, 200);
  p.input(v, 500, 200);
  assert(p.a > 800 && p.b == 760);
  p.drag = 0;
  p.draw(v, buf);
  assert(p.input(v, 740, 26) == Panel::Halt);
  assert(p.input(v, 600, 26) == Panel::Apply && v.run == Single);
  assert(p.input(v, 500, 26) == Panel::Apply && v.run == Running);
  assert(p.input(v, 760, 90) == Panel::Apply && v.settings.rate == 11);
  assert(p.input(v, 762, 260) == Panel::Apply && v.settings.falling);
  assert(p.input(v, 750, 376) == Panel::Apply && v.settings.mv == 0);
  p.input(v, 40, 450);
  assert(p.page == Panel::Setup);
  assert(p.input(v, 600, 120) == Panel::Apply && v.settings.probe == 1);
  p.input(v, 400, 435);
  p.input(v, 215, 455);
  assert(p.page == Panel::TriggerMenu);
  p.draw(v, buf);
  v.frame = nullptr;
  p.input(v, 580, 134);
  assert(v.settings.source == PulseGE);
  p.input(v, 400, 435);
  p.draw(v, buf);
  for (int y = 0; y < 480; y += 17)
    for (int x = 0; x < 800; x += 41) {
      p.drag = 0;
      p.input(v, x, y);
      p.draw(v, buf);
      assert(!v.settings.output && trigger(v.settings, v.cal) >= 0);
    }
}
