// midp_vita.cpp -- PS Vita implementation of the a1 MIDP/Nokia shim.
//
// Same split as ../src_a1/midp.cpp: the Java-facing surface (string helpers,
// Image, Graphics -- including Nokia DirectGraphics --, RecordStore, resource
// loading) is the port's own generic code and is carried over unchanged in
// behaviour. Only the platform-backed parts are replaced:
//
//   GDI+        -> stb_image                 (PNG decoding)
//   Win32 file  -> stdio on ux0:data         (resources, RMS saves, log)
//   MCI/PlaySound -> SDL2_mixer              (wav cues, MIDI music)
//   GDI window  -> vita2d                    (176x220 canvas -> 960x544)
//   Win32 input -> SceCtrl                   (see input_vita.cpp)
//
// Storage layout on the console:
//   ux0:data/GoingMobile/data/     the unpacked a1 jar (mapData.txt and the rest)
//   ux0:data/GoingMobile/saves/    RecordStore files + audio.log
//   ux0:data/GoingMobile/display.cfg
#include "midp.h"
#include "input.h"

#include <vita2d.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <SDL.h>
#include <SDL_mixer.h>

// ---- java.lang helpers ---------------------------------------------------

int length(const String& s) { return (int)s.size(); }
char charAt(const String& s, int i) { return (char)(uint8_t)s[(size_t)i]; }
String substring(const String& s, int b, int e) {
  return s.substr((size_t)b, (size_t)(e - b));
}
String trim(const String& s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == String::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}
String toUpperCase(const String& s) {
  String r = s;
  for (auto& c : r)
    if (c >= 'a' && c <= 'z') c -= 32;
  return r;
}
bool equals(const String& a, const String& b) { return a == b; }
String valueOf(int v) {
  char b[24];
  snprintf(b, sizeof b, "%d", v);
  return b;
}
int indexOf(const String& s, char c) {
  size_t p = s.find(c);
  return p == String::npos ? -1 : (int)p;
}

jlong currentTimeMillis() { return (jlong)(sceKernelGetProcessTimeWide() / 1000); }
void arraycopy(const void* src, int srcPos, void* dst, int dstPos, int len) {
  memmove((uint8_t*)dst + dstPos, (const uint8_t*)src + srcPos, (size_t)len);
}
void sleepMs(int ms) {
  if (ms > 0) sceKernelDelayThread((SceUInt)ms * 1000u);
}

// ---- filesystem ----------------------------------------------------------

static const char* kHomeDir = "ux0:data/GoingMobile";

static String g_dataDir;

static String homeDir() { return kHomeDir; }

static String rmsDir() { return String(kHomeDir) + "/saves"; }

static bool fileExists(const String& p) {
  FILE* f = fopen(p.c_str(), "rb");
  if (!f) return false;
  fclose(f);
  return true;
}

static void ensureDir(const String& p) { sceIoMkdir(p.c_str(), 0777); }

// ---- resources -----------------------------------------------------------

bool setDataDir(const String& dir) {
  // mapData.txt is a1-only (see the Windows port's comment in ../src_a1/midp.cpp).
  if (!fileExists(dir + "/mapData.txt")) return false;
  g_dataDir = dir;
  return true;
}

String getDataDir() { return g_dataDir; }

String resourcePath(const String& path) {
  if (g_dataDir.empty()) return "";
  String rel = (path.size() > 0 && path[0] == '/') ? path.substr(1) : path;
  return g_dataDir + "/" + rel;
}

bool resourceExists(const String& path) { return fileExists(resourcePath(path)); }

ByteArray loadResource(const String& path) {
  ByteArray out;
  FILE* f = fopen(resourcePath(path).c_str(), "rb");
  if (!f) return out;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n > 0 && n < 64 * 1024 * 1024) {
    out.resize((size_t)n);
    if (fread(out.data(), 1, (size_t)n, f) != (size_t)n) out.clear();
  }
  fclose(f);
  return out;
}

// ---- Image ---------------------------------------------------------------

Image* Image::createImage(const String& path) {
  String p = resourcePath(path);
  if (p.empty()) return nullptr;
  ByteArray bytes = loadResource(path);
  if (bytes.empty()) return nullptr;
  int w = 0, h = 0, n = 0;
  stbi_uc* data = stbi_load_from_memory((const stbi_uc*)bytes.data(), (int)bytes.size(),
                                        &w, &h, &n, 4);
  if (!data || w <= 0 || h <= 0) {
    if (data) stbi_image_free(data);
    return nullptr;
  }
  Image* img = new Image();
  img->w = w;
  img->h = h;
  img->px.resize((size_t)w * h);
  for (size_t i = 0, count = (size_t)w * h; i < count; i++) {
    uint32_t r = data[i * 4 + 0], g = data[i * 4 + 1], b = data[i * 4 + 2], a = data[i * 4 + 3];
    img->px[i] = (a << 24) | (r << 16) | (g << 8) | b;  // 0xAARRGGBB, same as the Win32 build
  }
  stbi_image_free(data);
  return img;
}

Image* Image::createImage(int width, int height) {
  Image* img = new Image();
  img->w = width;
  img->h = height;
  img->px.assign((size_t)width * height, 0xFF000000u);
  return img;
}

// ---- Graphics ------------------------------------------------------------
// Carried over from ../src_a1/midp.cpp unchanged: the renderer is pure
// software, writing 0xAARRGGBB into Image::px, so only the decoder and the
// presentation moved to the Vita.

static inline uint32_t rgbToNative(int rgb) {
  uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void Graphics::setClip(int x, int y, int w, int h) {
  x += transX_; y += transY_;
  if (!target_) { clipW_ = -1; return; }
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > target_->w) w = target_->w - x;
  if (y + h > target_->h) h = target_->h - y;
  if (w < 0) w = 0;
  if (h < 0) h = 0;
  clipX_ = x; clipY_ = y; clipW_ = w; clipH_ = h;
}

void Graphics::clipRect(int x, int y, int w, int h) {
  x += transX_; y += transY_;
  if (clipW_ == -1) { setClip(x - transX_, y - transY_, w, h); return; }
  int x0 = std::max(x, clipX_), y0 = std::max(y, clipY_);
  int x1 = std::min(x + w, clipX_ + clipW_), y1 = std::min(y + h, clipY_ + clipH_);
  clipX_ = x0; clipY_ = y0;
  clipW_ = x1 > x0 ? x1 - x0 : 0;
  clipH_ = y1 > y0 ? y1 - y0 : 0;
}

void Graphics::translate(int dx, int dy) { transX_ += dx; transY_ += dy; }

void Graphics::fillArc(int x, int y, int w, int h, int, int) {
  if (w <= 0 || h <= 0) return;
  double a = w / 2.0, b = h / 2.0;
  for (int yy = 0; yy < h; yy++) {
    double dy = (yy + 0.5 - b) / b;
    double t = 1.0 - dy * dy;
    if (t <= 0) continue;
    int half = (int)(a * std::sqrt(t) + 0.5);
    int cx = x + (int)a;
    fillRect(cx - half, y + yy, 2 * half + (w & 1 ? 1 : 0), 1);
  }
}

void Graphics::fillRect(int x, int y, int w, int h) {
  if (!target_ || w <= 0 || h <= 0) return;
  x += transX_; y += transY_;
  uint32_t c = rgbToNative(color_);
  int x0 = std::max(x, clipX_), x1 = std::min(x + w, clipX_ + clipW_);
  int y0 = std::max(y, clipY_), y1 = std::min(y + h, clipY_ + clipH_);
  if (clipW_ == -1) { x0 = std::max(x, 0); x1 = std::min(x + w, target_->w);
                      y0 = std::max(y, 0); y1 = std::min(y + h, target_->h); }
  for (int yy = y0; yy < y1; yy++) {
    uint32_t* row = &target_->px[(size_t)yy * target_->w];
    for (int xx = x0; xx < x1; xx++) row[xx] = c;
  }
}

void Graphics::drawRect(int x, int y, int w, int h) {
  fillRect(x, y, w + 1, 1);
  if (h > 0) fillRect(x, y + h, w + 1, 1);
  if (h > 1) {
    fillRect(x, y + 1, 1, h - 1);
    if (w > 0) fillRect(x + w, y + 1, 1, h - 1);
  }
}

void Graphics::drawLine(int x1, int y1, int x2, int y2) {
  int dx = abs(x2 - x1), dy = abs(y2 - y1);
  int sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
  int err = dx - dy;
  int x = x1, y = y1;
  while (true) {
    fillRect(x, y, 1, 1);
    if (x == x2 && y == y2) break;
    int e2 = 2 * err;
    if (e2 > -dy) { err -= dy; x += sx; }
    if (e2 < dx) { err += dx; y += sy; }
  }
}

void Graphics::fillRoundRect(int x, int y, int w, int h, int arcWidth, int arcHeight) {
  (void)arcWidth; (void)arcHeight;
  fillRect(x, y, w, h);
}

void Graphics::drawImage(Image* img, int x, int y, int anchor) {
  if (!img || img->isNull() || !target_) return;
  int w = img->w, h = img->h;
  if ((anchor & RIGHT) != 0) x -= w;
  else if ((anchor & HCENTER) != 0) x -= w / 2;
  if ((anchor & BOTTOM) != 0) y -= h;
  else if ((anchor & VCENTER) != 0) y -= h / 2;
  x += transX_; y += transY_;
  int x0 = std::max(x, clipX_), y0 = std::max(y, clipY_);
  int x1 = std::min(x + w, clipX_ + clipW_), y1 = std::min(y + h, clipY_ + clipH_);
  if (clipW_ == -1) { x0 = std::max(x, 0); y0 = std::max(y, 0);
                      x1 = std::min(x + w, target_->w); y1 = std::min(y + h, target_->h); }
  if (x0 >= x1 || y0 >= y1) return;
  for (int yy = y0; yy < y1; yy++) {
    uint32_t* drow = &target_->px[(size_t)yy * target_->w];
    const uint32_t* srow = &img->px[(size_t)(yy - y) * w + (size_t)(x0 - x)];
    for (int xx = x0; xx < x1; xx++, srow++) {
      uint32_t c = *srow, a = (c >> 24) & 0xFF;
      if (a == 0xFF) drow[xx] = c;
      else if (a != 0) {
        uint32_t d = drow[xx], da = 255 - a;
        uint32_t r = (((c >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * da) / 255;
        uint32_t g = (((c >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * da) / 255;
        uint32_t b = ((c & 0xFF) * a + (d & 0xFF) * da) / 255;
        drow[xx] = 0xFF000000u | (r << 16) | (g << 8) | b;
      }
    }
  }
}

// ---- Nokia DirectGraphics ------------------------------------------------

void Graphics::drawImageManip(Image* img, int x, int y, int anchor, int manipulation) {
  if (!img || img->isNull() || !target_) return;
  bool nokia = manipulation >= 90;
  int nRot = 0;
  bool nFh = false, nFv = false;
  if (nokia) {
    nRot = manipulation & 0x1FFF;
    nFh = (manipulation & 8192) != 0;
    nFv = (manipulation & 16384) != 0;
    manipulation = 0;
  }
  int w = img->w, h = img->h;
  bool rot = nokia ? (nRot == 90 || nRot == 270)
                   : (manipulation >= 1 && manipulation <= 7 && manipulation != 4 && manipulation != 6);
  int dw = w, dh = h;
  if (rot) { dw = h; dh = w; }
  if ((anchor & RIGHT) != 0) x -= dw;
  else if ((anchor & HCENTER) != 0) x -= dw / 2;
  if ((anchor & BOTTOM) != 0) y -= dh;
  else if ((anchor & VCENTER) != 0) y -= dh / 2;
  x += transX_; y += transY_;
  int X0 = std::max(x, clipX_), Y0 = std::max(y, clipY_);
  int X1 = std::min(x + dw, clipX_ + clipW_), Y1 = std::min(y + dh, clipY_ + clipH_);
  if (clipW_ == -1) { X0 = std::max(x, 0); Y0 = std::max(y, 0);
                      X1 = std::min(x + dw, target_->w); Y1 = std::min(y + dh, target_->h); }
  for (int dy = Y0; dy < Y1; dy++) {
    int dyy = dy - y;
    for (int dx = X0; dx < X1; dx++) {
      int dxx = dx - x;
      int sx = dxx, sy = dyy;
      if (nokia) {
        int rx = nFh ? dw - 1 - dxx : dxx, ry = nFv ? dh - 1 - dyy : dyy;
        switch (nRot) {
          case 90:  sx = w - 1 - ry; sy = rx; break;
          case 180: sx = w - 1 - rx; sy = h - 1 - ry; break;
          case 270: sx = ry; sy = h - 1 - rx; break;
          default:  sx = rx; sy = ry; break;
        }
      } else switch (manipulation) {
        case MANIP_ROT_90:        sx = dyy; sy = h - 1 - dxx; break;
        case MANIP_ROT_180:      sx = w - 1 - dxx; sy = h - 1 - dyy; break;
        case MANIP_ROT_270:      sx = w - 1 - dyy; sy = dxx; break;
        case MANIP_MIRROR:       sx = w - 1 - dxx; break;
        case MANIP_MIRROR_ROT_90:  sx = w - 1 - dyy; sy = h - 1 - dxx; break;
        case MANIP_MIRROR_ROT_180: sx = dxx; sy = h - 1 - dyy; break;
        case MANIP_MIRROR_ROT_270: sx = dyy; sy = dxx; break;
        default: break;
      }
      if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
      uint32_t c = img->px[(size_t)sy * w + sx], a = (c >> 24) & 0xFF;
      uint32_t* d = &target_->px[(size_t)dy * target_->w + dx];
      if (a == 0xFF) *d = c;
      else if (a != 0) {
        uint32_t base = *d, da = 255 - a;
        uint32_t r = (((c >> 16) & 0xFF) * a + ((base >> 16) & 0xFF) * da) / 255;
        uint32_t g = (((c >> 8) & 0xFF) * a + ((base >> 8) & 0xFF) * da) / 255;
        uint32_t b = ((c & 0xFF) * a + (base & 0xFF) * da) / 255;
        *d = 0xFF000000u | (r << 16) | (g << 8) | b;
      }
    }
  }
}

void Graphics::fillPolygon(const int* xs, const int* ys, int n, int argb) {
  for (int k2 = 1; k2 + 1 < n; k2++)
    fillTriangle(xs[0], ys[0], xs[k2], ys[k2], xs[k2 + 1], ys[k2 + 1], argb);
}

void Graphics::drawTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argb) {
  int saved = color_;
  color_ = argb & 0xFFFFFF;
  drawLine(x1, y1, x2, y2);
  drawLine(x2, y2, x3, y3);
  drawLine(x3, y3, x1, y1);
  color_ = saved;
}

void Graphics::fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argb) {
  if (!target_) return;
  int a = (argb >> 24) & 0xFF;
  int rgb = argb & 0xFFFFFF;
  x1 += transX_; y1 += transY_; x2 += transX_; y2 += transY_; x3 += transX_; y3 += transY_;
  int minX = std::min(x1, std::min(x2, x3)), maxX = std::max(x1, std::max(x2, x3));
  int minY = std::min(y1, std::min(y2, y3)), maxY = std::max(y1, std::max(y2, y3));
  int area2 = (x2 - x1) * (y3 - y1) - (x3 - x1) * (y2 - y1);
  if (area2 == 0) return;
  int X0 = std::max(minX, clipX_), Y0 = std::max(minY, clipY_);
  int X1 = std::max(std::min(maxX + 1, clipX_ + clipW_), X0);
  int Y1 = std::max(std::min(maxY + 1, clipY_ + clipH_), Y0);
  if (clipW_ == -1) { X0 = std::max(minX, 0); Y0 = std::max(minY, 0);
                      X1 = std::min(maxX + 1, target_->w); Y1 = std::min(maxY + 1, target_->h); }
  uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
  for (int py = Y0; py < Y1; py++) {
    for (int px = X0; px < X1; px++) {
      int w0 = (x2 - px) * (y3 - py) - (x3 - px) * (y2 - py);
      int w1 = (x3 - px) * (y1 - py) - (x1 - px) * (y3 - py);
      int w2 = (x1 - px) * (y2 - py) - (x2 - px) * (y1 - py);
      if (!((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0))) continue;
      uint32_t* d = &target_->px[(size_t)py * target_->w + px];
      if (a == 0xFF) *d = 0xFF000000u | (r << 16) | (g << 8) | b;
      else if (a != 0) {
        uint32_t base = *d, da = 255 - a;
        uint32_t rr = (r * a + ((base >> 16) & 0xFF) * da) / 255;
        uint32_t gg = (g * a + ((base >> 8) & 0xFF) * da) / 255;
        uint32_t bb = (b * a + (base & 0xFF) * da) / 255;
        *d = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
      }
    }
  }
}

// ---- RecordStore ---------------------------------------------------------
// Same file format as the Win32 build (int32 length + payload per record), so
// saves stay portable between the two ports.

static String rmsPath(const char* name) { return rmsDir() + "/" + name + ".rms"; }

RecordStore* RecordStore::openRecordStore(const char* name, bool createIfNecessary) {
  ensureDir(homeDir());
  ensureDir(rmsDir());
  String p = rmsPath(name);
  if (!fileExists(p)) {
    if (!createIfNecessary) return nullptr;
    FILE* f = fopen(p.c_str(), "wb");
    if (f) fclose(f);
  }
  RecordStore* rs = new RecordStore();
  rs->path_ = p;
  rs->load();
  return rs;
}

void RecordStore::deleteRecordStore(const char* name) { remove(rmsPath(name).c_str()); }

RecordStore::~RecordStore() { if (dirty_) save(); }

void RecordStore::load() {
  records_.clear();
  FILE* f = fopen(path_.c_str(), "rb");
  if (!f) return;
  for (int id = 1; id <= 4; id++) {
    jint len = 0;
    if (fread(&len, 1, 4, f) != 4 || len < 0 || len > (1 << 20)) break;
    std::vector<jbyte> rec((size_t)len);
    if (len > 0 && fread(rec.data(), 1, (size_t)len, f) != (size_t)len) rec.clear();
    records_.push_back(std::move(rec));
  }
  fclose(f);
}

void RecordStore::save() {
  ensureDir(rmsDir());
  FILE* f = fopen(path_.c_str(), "wb");
  if (!f) return;
  for (auto& rec : records_) {
    jint len = (jint)rec.size();
    fwrite(&len, 1, 4, f);
    if (len > 0) fwrite(rec.data(), 1, (size_t)len, f);
  }
  fclose(f);
  dirty_ = false;
}

int RecordStore::getNumRecords() { return (int)records_.size(); }

void RecordStore::addRecord(const jbyte* data, int offset, int length) {
  records_.push_back(std::vector<jbyte>(data + offset, data + offset + length));
  dirty_ = true;
  save();
}

void RecordStore::setRecord(int id, const jbyte* data, int offset, int length) {
  if (id < 1 || id > (int)records_.size()) return;
  records_[(size_t)id - 1].assign(data + offset, data + offset + length);
  dirty_ = true;
  save();
}

int RecordStore::getRecord(int id, jbyte* buffer, int offset) {
  if (id < 1 || id > (int)records_.size()) return 0;
  auto& rec = records_[(size_t)id - 1];
  if (!rec.empty()) memcpy(buffer + offset, rec.data(), rec.size());
  return (int)rec.size();
}

int RecordStore::getRecordSize(int id) {
  if (id < 1 || id > (int)records_.size()) return 0;
  return (int)records_[(size_t)id - 1].size();
}

void RecordStore::closeRecordStore() { if (dirty_) save(); }

// ---- audio log -----------------------------------------------------------

void audioLog(const std::string& line) {
  ensureDir(homeDir());
  FILE* f = fopen((homeDir() + "/audio.log").c_str(), "a");
  if (!f) return;
  fprintf(f, "%s\n", line.c_str());
  fclose(f);
}

// ---- SoundPlayer (MMAPI subset via SDL2_mixer) ---------------------------

// src_a1/SoundPlayer.java's soundFiles/soundFormats tables: only MENU (5) is
// MIDI, the rest are .wav.
static const char* kSoundFileNames[6] = {"death", "bubble", "shoot", "msound", "box", "menu"};
static const bool kSoundIsWav[6] = {true, true, true, true, true, false};

namespace {
bool g_audio = false;
Mix_Chunk* g_chunk[6] = {};
Mix_Music* g_music = nullptr;
int g_menuMusicLoaded = 0;
}  // namespace

void SoundPlayer::loadAll() {
  if (SDL_Init(SDL_INIT_AUDIO) != 0) {
    audioLog(String("SDL_Init(audio) failed: ") + SDL_GetError());
    return;
  }
  if (Mix_OpenAudio(44100, AUDIO_S16SYS, 2, 1024) != 0) {
    audioLog(String("Mix_OpenAudio failed: ") + Mix_GetError());
    return;
  }
  Mix_AllocateChannels(8);
  g_audio = true;
  audioLog(String("audio: ") + std::to_string(Mix_GetNumChunkDecoders()) + " chunk decoders, " +
           std::to_string(Mix_GetNumMusicDecoders()) + " music decoders");

  for (int i = 0; i < 6; i++) {
    String ext = kSoundIsWav[i] ? ".wav" : ".mid";
    String p = resourcePath(String("/") + kSoundFileNames[i] + ext);
    isWav_[i] = kSoundIsWav[i];
    soundFiles_[i] = fileExists(p) ? p : "";
    if (soundFiles_[i].empty()) {
      audioLog("sound file missing: " + p);
      continue;
    }
    if (kSoundIsWav[i]) {
      g_chunk[i] = Mix_LoadWAV(soundFiles_[i].c_str());
      if (!g_chunk[i]) audioLog("Mix_LoadWAV failed for " + soundFiles_[i] + ": " + Mix_GetError());
    } else {
      g_music = Mix_LoadMUS(soundFiles_[i].c_str());
      if (!g_music) audioLog("Mix_LoadMUS failed for " + soundFiles_[i] + ": " + Mix_GetError());
      else g_menuMusicLoaded = 1;
    }
  }
}

std::string SoundPlayer::runSoundTest() {
  audioLog("sound test: data folder '" + getDataDir() + "'");
  int ok = 0, total = 0;
  for (int i = 0; i < 6; i++) {
    if (!kSoundIsWav[i]) continue;
    total++;
    if (!g_chunk[i]) { audioLog(String(kSoundFileNames[i]) + ".wav: NOT LOADED"); continue; }
    int ch = Mix_PlayChannel(-1, g_chunk[i], 0);
    audioLog(String(kSoundFileNames[i]) + ".wav: " + (ch >= 0 ? "OK" : "FAILED") + " (" + Mix_GetError() + ")");
    ok += ch >= 0 ? 1 : 0;
    SDL_Delay(400);
  }
  std::string summary = "Sound effects: " + std::to_string(ok) + " of " + std::to_string(total) +
                        " played. Music (MIDI): " + (g_menuMusicLoaded ? "loaded" : "unavailable");
  audioLog(summary);
  return summary;
}

void SoundPlayer::queue(int id) { queue(id, 1); }

void SoundPlayer::queue(int id, int loop) {
  if (pendingSound_ == -1) {
    pendingSound_ = id;
    pendingLoop_ = loop;
  }
}

bool SoundPlayer::playMenuLoop(bool) {
  queue(MENU, -1);
  return true;
}

void SoundPlayer::haltPlayer() {
  if (!g_audio) return;
  Mix_HaltChannel(-1);
  Mix_HaltMusic();
  playing_ = false;
  playingId_ = -1;
}

void SoundPlayer::stop() {
  pendingSound_ = -1;
  haltPlayer();
}

void SoundPlayer::update() {
  if (pendingSound_ < 0) return;
  int id = pendingSound_;
  int loop = pendingLoop_;
  pendingSound_ = -1;
  if (id > 5 || !g_audio) return;
  if (kSoundIsWav[id]) {
    if (!g_chunk[id]) return;
    if (Mix_PlayChannel(-1, g_chunk[id], loop < 0 ? -1 : 0) < 0)
      audioLog(String("Mix_PlayChannel failed for ") + kSoundFileNames[id] + ": " + Mix_GetError());
    return;
  }
  if (!g_music) return;
  Mix_VolumeMusic(MIX_MAX_VOLUME / 2);
  if (Mix_PlayMusic(g_music, loop < 0 ? -1 : 0) != 0)
    audioLog(String("Mix_PlayMusic failed: ") + Mix_GetError());
  g_menuMusicLoaded = 1;
}

// ---- platform (vita2d presentation) --------------------------------------

namespace platform {
Image canvas;

// The frame is uploaded by the CPU, so the texture is a plain linear GXM
// texture over an uncached memory block: no swizzling to do per frame and no
// cache maintenance to get wrong (this vita2d build has no
// vita2d_texture_set_data). vita2d only reads the gxm_tex member of the
// struct, so a hand-built texture draws exactly like an allocated one.
static vita2d_texture g_texStorage = {};
static vita2d_texture* g_tex = nullptr;
static SceUID g_texUID = -1;
static uint32_t* g_pixels = nullptr;
static int g_stridePx = 0;
static bool g_quit = false;
static void (*g_onChar)(int) = nullptr;

static void* g_texBase = nullptr;
static SceSize g_texBytes = 0;

static void freeTexture() {
  if (g_tex) vita2d_wait_rendering_done();  // the GPU may still be sampling it
  if (g_texBase) {
    sceGxmUnmapMemory(g_texBase);
    g_texBase = nullptr;
  }
  if (g_texUID >= 0) {
    sceKernelFreeMemBlock(g_texUID);
    g_texUID = -1;
  }
  g_tex = nullptr;
  g_pixels = nullptr;
}

static void makeTexture(int w, int h) {
  freeTexture();
  g_stridePx = (w + 7) & ~7;  // keep the row pitch a multiple of 8 pixels
  // Mem blocks are page granular: round the request up to 4 KiB.
  const size_t bytes = (((size_t)g_stridePx * (size_t)h * 4) + 0xFFF) & ~(size_t)0xFFF;
  g_texUID = sceKernelAllocMemBlock("rac_gm_canvas", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                    (SceSize)bytes, nullptr);
  if (g_texUID < 0) return;
  void* base = nullptr;
  if (sceKernelGetMemBlockBase(g_texUID, &base) < 0) {
    audioLog("gxm: sceKernelGetMemBlockBase failed");
    return;
  }
  // Without this the GPU samples an address it has no mapping for, which is a
  // guaranteed GPU crash at the first draw (vita2d does it for its own
  // textures; a hand-built one has to do it itself).
  int mapResult = sceGxmMapMemory(base, (SceSize)bytes, SCE_GXM_MEMORY_ATTRIB_READ);
  if (mapResult < 0) {
    audioLog("gxm: sceGxmMapMemory failed 0x" + std::to_string((unsigned)mapResult));
    return;
  }
  g_texBase = base;
  g_texBytes = (SceSize)bytes;
  memset(base, 0, bytes);
  g_pixels = (uint32_t*)base;
  memset(&g_texStorage, 0, sizeof g_texStorage);
  sceGxmTextureInitLinearStrided(&g_texStorage.gxm_tex, base, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                 (unsigned)w, (unsigned)h, (unsigned)(g_stridePx * 4));
  vita2d_texture_set_filters(&g_texStorage, SCE_GXM_TEXTURE_FILTER_POINT,
                             SCE_GXM_TEXTURE_FILTER_POINT);
  g_tex = &g_texStorage;
  audioLog("gxm: canvas texture " + std::to_string(w) + "x" + std::to_string(h) +
           " stride " + std::to_string(g_stridePx * 4) + " bytes, mapped");
}

bool initWindow(bool) {
  canvas.w = 176;
  canvas.h = 220;
  canvas.px.assign(176u * 220u, 0xFF000000u);
  vita2d_init();
  vita2d_set_clear_color(RGBA8(0, 0, 0, 255));
  makeTexture(canvas.w, canvas.h);
  return g_tex != nullptr;
}

void setCharCallback(void (*onChar)(int)) { g_onChar = onChar; }

void pumpEvents() {
  // Quit gesture: hold SELECT + both shoulder buttons. The game's own keys
  // never use that combination, and the Vita's PS button belongs to the system.
  static int holdFrames = 0;
  SceCtrlData pad = {};
  if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
    const unsigned combo = SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER;
    if ((pad.buttons & combo) == combo) {
      if (++holdFrames > 30) g_quit = true;
    } else {
      holdFrames = 0;
    }
  }
}

void present() {
  static bool loggedFirstFrame = false;
  if (!g_tex || !g_pixels) return;
  if (!loggedFirstFrame) {
    loggedFirstFrame = true;
    audioLog("gxm: first present");
  }
  const int w = canvas.w, h = canvas.h;
  // 0xAARRGGBB -> RGBA bytes, which is what the A8B8G8R8 texture expects.
  for (int y = 0; y < h; y++) {
    const uint32_t* src = &canvas.px[(size_t)y * w];
    uint32_t* row = g_pixels + (size_t)y * g_stridePx;
    for (int x = 0; x < w; x++) {
      uint32_t c = src[x];
      row[x] = ((c >> 16) & 0xFF) | (c & 0xFF00) | ((c & 0xFF) << 16) | (c & 0xFF000000u);
    }
  }

  const float sw = 960.0f, sh = 544.0f;
  float scale = sh / (float)h;
  float dw = w * scale;
  vita2d_start_drawing();
  vita2d_clear_screen();
  vita2d_draw_texture_part_scale(g_tex, (sw - dw) * 0.5f, 0.0f, 0.0f, 0.0f,
                                 (float)w, (float)h, scale, scale);
  vita2d_end_drawing();
  vita2d_swap_buffers();
}

void requestQuit() { g_quit = true; }

void clientSize(int& w, int& h) {
  w = 960;
  h = 544;
}

void resizeCanvas(int w, int h) {
  canvas.w = w;
  canvas.h = h;
  canvas.px.assign((size_t)w * (size_t)h, 0xFF000000u);
  makeTexture(w, h);
}

void toggleFullscreen() {}
bool isFullscreen() { return true; }
bool quitRequested() { return g_quit; }

// BMP dumper kept for parity with the Windows build (HEADLESS verification
// used it); on the Vita it writes into the game's data folder.
void screenshot(const char* tag) {
  static int counter = 0;
  char name[160];
  snprintf(name, sizeof name, "%s/screenshot_%s_%02d.bmp", kHomeDir, tag, counter++);
  FILE* f = fopen(name, "wb");
  if (!f) return;
  int w = canvas.w, h = canvas.h;
  int rowBytes = ((w * 3 + 3) / 4) * 4;
  uint8_t fh[14] = {'B', 'M', 0, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0};
  uint32_t fileSize = 54 + (uint32_t)(rowBytes * h);
  fh[2] = (uint8_t)(fileSize & 0xFF); fh[3] = (uint8_t)((fileSize >> 8) & 0xFF);
  fh[4] = (uint8_t)((fileSize >> 16) & 0xFF); fh[5] = (uint8_t)((fileSize >> 24) & 0xFF);
  uint8_t ih[40] = {};
  auto put32 = [](uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
  };
  put32(ih + 0, 40);
  put32(ih + 4, (uint32_t)w);
  put32(ih + 8, (uint32_t)h);
  ih[12] = 1;
  ih[14] = 24;
  put32(ih + 20, (uint32_t)(rowBytes * h));
  fwrite(fh, 1, sizeof fh, f);
  fwrite(ih, 1, sizeof ih, f);
  std::vector<uint8_t> row((size_t)rowBytes, 0);
  for (int y = h - 1; y >= 0; y--) {
    for (int x = 0; x < w; x++) {
      uint32_t c = canvas.px[(size_t)y * w + x];
      row[(size_t)x * 3 + 0] = (uint8_t)(c & 0xFF);
      row[(size_t)x * 3 + 1] = (uint8_t)((c >> 8) & 0xFF);
      row[(size_t)x * 3 + 2] = (uint8_t)((c >> 16) & 0xFF);
    }
    fwrite(row.data(), 1, row.size(), f);
  }
  fclose(f);
}

}  // namespace platform
