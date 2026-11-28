// input_vita.cpp -- see ../src_a1/input.h.
//
// The PC version's keyboard/XInput tables are replaced by a SceCtrl table.
// Everything below the table -- Action -> phone key code per context, the
// reference counting so two sources can hold the same key, the menu repeat
// rule -- is the same logic as ../src_a1/input.cpp.
#include "input.h"
#include "midp.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <map>

namespace input {
namespace {

void (*g_down)(int) = nullptr;
void (*g_up)(int) = nullptr;
Context (*g_context)() = nullptr;

// Stick directions get ids above the button mask so they never collide.
constexpr unsigned kStickLeft = 0x1000, kStickRight = 0x1001, kStickUp = 0x1002,
                   kStickDown = 0x1003;

struct Binding { unsigned source; Action action; };

const Binding kPad[] = {
    {SCE_CTRL_LEFT, Action::Left},     {kStickLeft, Action::Left},
    {SCE_CTRL_RIGHT, Action::Right},   {kStickRight, Action::Right},
    {SCE_CTRL_UP, Action::Up},         {kStickUp, Action::Up},
    {SCE_CTRL_DOWN, Action::Down},     {kStickDown, Action::Down},
    {SCE_CTRL_CROSS, Action::Fire},
    {SCE_CTRL_SQUARE, Action::Melee},
    {SCE_CTRL_TRIANGLE, Action::Wheel},
    {SCE_CTRL_CIRCLE, Action::Jump},
    {SCE_CTRL_START, Action::Pause},
    {SCE_CTRL_LTRIGGER, Action::Melee},
    {SCE_CTRL_RTRIGGER, Action::Secondary},
};

// Game key code for an action in a context; 0 = the action does nothing here.
int translate(Action a, Context c) {
  switch (c) {
    case Context::Gameplay:
      switch (a) {
        case Action::Left: return KEY_LEFT;
        case Action::Right: return KEY_RIGHT;
        // Jump is "up" in this engine: Player.tick() jumps when game.cv == -1,
        // which the up direction sets. The keypad's 1/3 are *directional* jumps
        // (they force cv to -3/-4, so Ratchet hops sideways) -- not what we want.
        case Action::Up: case Action::Jump: return KEY_UP;
        case Action::Down: return KEY_DOWN;
        case Action::Fire: case Action::Confirm: return KEY_FIRE;
        case Action::Melee: return KEY_STAR;
        case Action::Wheel: return 35;  // '#'
        case Action::Pause: return KEY_SOFT_LEFT;
        case Action::Back: return KEY_SOFT_RIGHT;
        case Action::Secondary: return 35;  // weapon wheel, same as Wheel
        default: return 0;
      }
    case Context::Menu:
      switch (a) {
        case Action::Left: return KEY_LEFT;
        case Action::Right: return KEY_RIGHT;
        case Action::Up: return KEY_UP;
        case Action::Down: return KEY_DOWN;
        // Circle keeps its PlayStation meaning outside gameplay: back/cancel.
        case Action::Jump: return KEY_SOFT_RIGHT;
        case Action::Fire: case Action::Confirm: return KEY_FIRE;
        case Action::Melee: case Action::Pause: case Action::Back: case Action::Secondary:
          return KEY_SOFT_RIGHT;
        default: return 0;
      }
    case Context::Text:
      switch (a) {
        case Action::Confirm: return KEY_FIRE;
        case Action::Back: return KEY_SOFT_RIGHT;
        default: return 0;
      }
  }
  return 0;
}

bool isDirection(Action a) {
  return a == Action::Left || a == Action::Right || a == Action::Up || a == Action::Down;
}

std::map<unsigned, int> g_emitted;  // held source -> game code it pressed
int g_refs[512] = {};

int refIndex(int code) {
  int i = code + 16;
  return (i >= 0 && i < 512) ? i : 0;
}

void press(unsigned source, Action action, bool isRepeat) {
  Context ctx = g_context ? g_context() : Context::Menu;
  int code = translate(action, ctx);
  if (isRepeat) {
    auto it = g_emitted.find(source);
    if (it != g_emitted.end() && ctx == Context::Menu && isDirection(action) && g_down)
      g_down(it->second);
    return;
  }
  if (g_emitted.count(source)) return;
  if (code == 0) return;
  g_emitted[source] = code;
  if (++g_refs[refIndex(code)] == 1 && g_down) g_down(code);
}

void release(unsigned source) {
  auto it = g_emitted.find(source);
  if (it == g_emitted.end()) return;
  int code = it->second;
  g_emitted.erase(it);
  if (--g_refs[refIndex(code)] == 0 && g_up) g_up(code);
}

}  // namespace

void init(void (*keyDown)(int), void (*keyUp)(int), Context (*context)()) {
  g_down = keyDown;
  g_up = keyUp;
  g_context = context;
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
}

// No keyboard on the Vita; kept so the shim's API matches the PC build.
void keyEvent(unsigned, bool, bool) {}

void releaseAll() {
  std::map<unsigned, int> held;
  held.swap(g_emitted);
  for (auto& kv : held)
    if (--g_refs[refIndex(kv.second)] == 0 && g_up) g_up(kv.second);
}

void poll() {
  static bool held[sizeof(kPad) / sizeof(kPad[0])] = {};
  static unsigned long long nextRepeatAt = 0;  // see the menu repeat below
  SceCtrlData pad = {};
  if (sceCtrlPeekBufferPositive(0, &pad, 1) <= 0) return;

  // Sticks are digital with hysteresis: engage past ~78%, release below ~60%.
  auto stick = [](unsigned src, int value, bool positive) {
    bool currently = g_emitted.count(src) != 0;
    int v = positive ? value : 255 - value;  // 255 = fully pressed in that direction
    return currently ? v > 155 : v > 200;
  };

  for (size_t i = 0; i < sizeof(kPad) / sizeof(kPad[0]); i++) {
    unsigned src = kPad[i].source;
    bool down;
    if (src == kStickLeft) down = stick(src, pad.lx, false);
    else if (src == kStickRight) down = stick(src, pad.lx, true);
    else if (src == kStickUp) down = stick(src, pad.ly, false);
    else if (src == kStickDown) down = stick(src, pad.ly, true);
    else down = (pad.buttons & src) != 0;

    if (down && !held[i]) {
      press(src, kPad[i].action, false);
      if (isDirection(kPad[i].action)) nextRepeatAt = 0;
    } else if (!down && held[i]) {
      release(src);
    }
    held[i] = down;
  }

  // Menu lists repeat while held; gameplay does not (same rule as the PC build).
  // The timing is in microseconds, not frames: at 60 fps a six-frame counter
  // repeated ten times a second, which skipped menu entries on a normal tap.
  constexpr unsigned long long kFirstRepeatUs = 400000;  // hold this long before repeating
  constexpr unsigned long long kRepeatUs = 150000;       // then this often
  const unsigned long long now = sceKernelGetProcessTimeWide();

  int heldDirection = -1;
  for (size_t i = 0; i < sizeof(kPad) / sizeof(kPad[0]); i++) {
    if (held[i] && isDirection(kPad[i].action)) {
      heldDirection = (int)i;
      break;
    }
  }
  if (heldDirection < 0) {
    nextRepeatAt = 0;  // released: the next press starts a fresh delay
  } else if (nextRepeatAt == 0) {
    nextRepeatAt = now + kFirstRepeatUs;
  } else if (now >= nextRepeatAt) {
    nextRepeatAt = now + kRepeatUs;
    press(kPad[heldDirection].source, kPad[heldDirection].action, true);
  }
}

}  // namespace input
