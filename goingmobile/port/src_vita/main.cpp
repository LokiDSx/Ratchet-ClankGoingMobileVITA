// main.cpp -- PS Vita entry point for the a1 port.
//
// Same structure as ../src_a1/main.cpp: boot the MIDlet exactly as
// startApp() does, then drive CanvasShell's tick/paint loop. The PC version's
// window, QueryPerformanceCounter pacing and --sound-test path are replaced
// by SceKernel timing, a vsync wait, and the vita2d presentation in
// midp_vita.cpp.
#include "canvasshell.h"
#include "midlet.h"
#include "game.h"
#include "intromanager.h"
#include "input.h"
#include "screen.h"
#include "midp.h"

#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include <cstdio>
#include <cstring>
#include <string>

static ratchetandclank* g_midlet = nullptr;

static void onKeyDown(int code) {
  if (g_midlet && g_midlet->canvas) g_midlet->canvas->keyPressed(code);
}
// Which mapping the bindings use right now: live gameplay, menu-style screens
// (menus, dialogue, cutscenes, weapon wheel), or typing a name.
static input::Context currentContext() {
  if (!g_midlet) return input::Context::Menu;
  if (g_midlet->gameStarted) {
    Game* game = g_midlet->game;
    return (game && game->b == 0 && !game->cD) ? input::Context::Gameplay : input::Context::Menu;
  }
  IntroManager* im = g_midlet->introManager;
  return (im && im->e == 15) ? input::Context::Text : input::Context::Menu;
}
static void onChar(int ch) {
  if (g_midlet && !g_midlet->gameStarted && g_midlet->introManager)
    g_midlet->introManager->textInput(ch);
}
static void onKeyUp(int code) {
  if (g_midlet && g_midlet->canvas) g_midlet->canvas->keyReleased(code);
}

// The unpacked a1 jar lives next to the game on the memory card
// (ux0:data/GoingMobile/data); app0:data stays as a fallback for a packed build.
static bool findDataDir() {
  static const char* kCandidates[] = {
      "ux0:data/GoingMobile/data",
      "app0:data",
      "ux0:data/GoingMobile",
  };
  for (const char* c : kCandidates)
    if (setDataDir(c)) return true;
  return false;
}

// Breadcrumbs for a crash report: ux0:data/GoingMobile/port.log.
static void portLog(const char* line) {
  FILE* f = fopen("ux0:data/GoingMobile/port.log", "a");
  if (!f) {
    sceIoMkdir("ux0:data/GoingMobile", 0777);
    f = fopen("ux0:data/GoingMobile/port.log", "a");
    if (!f) return;
  }
  fprintf(f, "%s\n", line);
  fclose(f);
}

int main(int, char**) {
  portLog("--- start");
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);

  if (!findDataDir()) {
    FILE* f = fopen("ux0:data/GoingMobile/port.log", "a");
    if (!f) {
      sceIoMkdir("ux0:data/GoingMobile", 0777);
      f = fopen("ux0:data/GoingMobile/port.log", "a");
    }
    if (f) {
      fprintf(f, "game data not found: expected ux0:data/GoingMobile/data/mapData.txt\n");
      fclose(f);
    }
    sceKernelExitProcess(1);
    return 1;
  }

  portLog((std::string("data dir: ") + getDataDir()).c_str());
  screen::load();
  portLog("screen: loaded display.cfg");
  if (!platform::initWindow(true)) {
    sceKernelExitProcess(1);
    return 1;
  }
  input::init(onKeyDown, onKeyUp, currentContext);
  platform::setCharCallback(onChar);

  portLog("platform: window ready");
  g_midlet = new ratchetandclank();
  g_midlet->startApp();
  portLog("midlet: startApp done");

  Graphics g(&platform::canvas);
  const double kStep = 0.033;  // the game's own ~30 Hz logic step
  double acc = 0;
  unsigned long long last = sceKernelGetProcessTimeWide();
  int frames = 0;

  while (!platform::quitRequested()) {
    platform::pumpEvents();
    input::poll();
    if (screen::update()) {  // resolution setting changed: repaint everything
      if (g_midlet->game) g_midlet->game->onScreenResize();
      if (g_midlet->introManager) g_midlet->introManager->f = (jbyte)(g_midlet->introManager->f | 3);
    }
    if (platform::quitRequested()) break;

    const int fps = screen::fpsTarget();
    if (fps == 0) {
      // Original cadence: one tick + one paint per ~33 ms, no interpolation.
      if (g_midlet->game) {
        g_midlet->game->interpAlpha = 1.0f;
        g_midlet->game->advanceAnim = true;
      }
      if (g_midlet->canvas) {
        g_midlet->canvas->tick();
        g_midlet->canvas->paint(&g);
        platform::present();
      }
      if (g_midlet->soundPlayer) g_midlet->soundPlayer->update();
      sceKernelDelayThread(33000);
      last = sceKernelGetProcessTimeWide();
      acc = 0;
    } else {
      unsigned long long now = sceKernelGetProcessTimeWide();
      acc += (double)(now - last) / 1000000.0;
      last = now;
      if (acc > 0.25) acc = 0.25;
      bool ticked = false;
      Game* game = g_midlet->game;
      bool live = g_midlet->gameStarted && game;
      for (int steps = 0; acc >= kStep && steps < 4; steps++) {
        if (live) game->snapshotForInterp();
        if (g_midlet->canvas) g_midlet->canvas->tick();
        acc -= kStep;
        ticked = true;
      }
      if (acc >= kStep) acc = 0;
      live = g_midlet->gameStarted && game;
      if (live) {
        game->interpAlpha = (float)(acc / kStep);
        game->advanceAnim = ticked;
      } else if (game) {
        game->interpAlpha = 1.0f;
        game->advanceAnim = true;
      }
      // Menus are drawn only when the logic advanced; the world every frame.
      if (g_midlet->canvas && (ticked || (live && game->b == 0))) {
        g_midlet->canvas->paint(&g);
        platform::present();
      }
      if (g_midlet->soundPlayer) g_midlet->soundPlayer->update();
      sceDisplayWaitVblankStart();  // 60 Hz presentation
    }

    frames++;
  }

  portLog("--- quit");
  sceKernelExitProcess(0);
  return 0;
}
