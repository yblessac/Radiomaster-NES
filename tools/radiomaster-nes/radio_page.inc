#include <atomic>

#include "page.h"
#include "choice.h"
#include "filechoice.h"
#include "hal/adc_driver.h"
#include "hal/gpio.h"
#include "stm32_gpio.h"
#include "hal/key_driver.h"
#include "hal/switch_driver.h"
#include "os/time.h"
#include "pulses/pulses.h"
#include "radiomaster_nes/nes/nes_session.h"

static constexpr char nesRomFolder[] = "/NES";
static constexpr char nesVersion[] = "v0.8a";

static constexpr const char* nesKeys[] = {"1", "2", "3", "4", "5", "6", "SYS", "MDL"};
static constexpr const char* nesActions[] = {"A", "B", "Select", "Start"};
static constexpr const char* nesControlsPath = "/NES/controls.bin";

static std::atomic<bool> nesActive{false};

void radiomasterNesClearAudio();
void radiomasterNesQueueAudio(const int16_t* samples, unsigned count);

bool radiomasterNesActive()
{
  return nesActive.load(std::memory_order_relaxed);
}

static bool nesRfOff()
{
  for (auto module : {INTERNAL_MODULE, EXTERNAL_MODULE}) {
    if (g_model.moduleData[module].type != MODULE_TYPE_NONE ||
        moduleState[module].protocol != PROTOCOL_CHANNELS_NONE ||
        modulePortPowered(module))
      return false;
  }
  // TX15 drives both module power-enable pins high to turn power on.
  return !gpio_read(INTMODULE_PWR_GPIO) && !gpio_read(EXTMODULE_PWR_GPIO);
}

static int readNesRom(void* context, void* destination, unsigned length)
{
  auto& file = *static_cast<FIL*>(context);
  auto* out = static_cast<uint8_t*>(destination);
  while (length) {
    const UINT chunk = length > 4096 ? 4096 : length;
    UINT got = 0;
    if (f_read(&file, out, chunk, &got) != FR_OK || got != chunk) return 0;
    out += chunk;
    length -= chunk;
  }
  return 1;
}

class RadiomasterNesPage : public Page
{
 public:
  RadiomasterNesPage() : Page(ICON_RADIO_TOOLS, PAD_ZERO)
  {
    header->setTitle("RADIOMASTER NES");
    header->setTitle2(nesVersion);
    loadControls();
    new FileChoice(body, {12, 12, 350, 36}, nesRomFolder, ".nes", FF_MAX_LFN,
                   [this]() { return romName.empty() ? std::string("Select game") : romName; },
                   [this](std::string name) { romName = std::move(name); },
                   false, "Select a NES game");
    new TextButton(body, {12, 58, 140, 36}, "Play", [this]() {
      startRequested = true;
      return 0;
    });
    for (unsigned i = 0; i < 4; ++i) {
      const coord_t x = 12 + (i % 2) * 206;
      const coord_t y = 104 + (i / 2) * 42;
      new StaticText(body, {x, y, 65, 36}, nesActions[i]);
      new Choice(body, {coord_t(x + 70), y, 110, 36}, nesKeys, 0, 7,
                 [this, i]() { return bindings[i]; },
                 [this, i](int key) {
                   if (bindings[i] == key) return;
                   for (auto& binding : bindings)
                     if (binding == key) binding = bindings[i];
                   bindings[i] = key;
                   if (!saveControls()) message("Controls active; SD save failed");
                 }, nesActions[i]);
    }
    status = new StaticText(body, {12, 188, LCD_W - 24, 42},
                            "Choose a .nes file from /NES");
  }

  void startGame()
  {
    if (active) return;
    if (romName.empty()) {
      message("Select a game first");
      return;
    }
    if (!nesRfOff()) {
      message("Blocked: turn both RF modules off");
      return;
    }

    FIL file;
    const auto path = std::string(nesRomFolder) + "/" + romName;
    if (f_open(&file, path.c_str(), FA_READ) != FR_OK) {
      message("Cannot open selected ROM");
      return;
    }
    const auto size = f_size(&file);
    const auto result = size <= 16 + 512 + 1024 * 1024
                            ? rm_nes_open(readNesRom, &file, size)
                            : RM_NES_SIZE;
    const auto closeResult = f_close(&file);
    if (result != RM_NES_OK) {
      switch (result) {
        case RM_NES_UNSUPPORTED: status->setText("Unsupported mapper " + std::to_string(rm_nes_mapper())); break;
        case RM_NES_FORMAT: message("Unsupported cartridge format or board variant"); break;
        case RM_NES_REGION: message("PAL ROM. Use an NTSC version."); break;
        case RM_NES_SIZE: message("Unsupported or incomplete ROM size"); break;
        case RM_NES_MEMORY: message("Insufficient NES memory"); break;
        case RM_NES_IO: message("ROM read error"); break;
        default: message("NES engine unavailable"); break;
      }
      return;
    }

    active = true;
    if (closeResult != FR_OK || !nesRfOff()) {
      stop(closeResult != FR_OK ? "SD close error" : "RF interlock opened");
      return;
    }

    pixels = static_cast<lv_color_t*>(
        calloc(RM_NES_MAX_WIDTH * RM_NES_MAX_HEIGHT, sizeof(lv_color_t)));
    if (!pixels) {
      stop("Insufficient display memory");
      return;
    }
    body->clear();
    status = nullptr;
    constexpr int guideWidth = 155;
    constexpr int guideX = LCD_W - guideWidth;
    new StaticText(body, {guideX, 15, guideWidth, 28}, "Right stick: Move");
    for (unsigned i = 0; i < 4; ++i)
      new StaticText(body, {guideX, coord_t(44 + i * 27), guideWidth, 27},
                     std::string(nesKeys[bindings[i]]) + ": " + nesActions[i]);
    new TextButton(body, {guideX, 159, guideWidth - 10, 36}, "Full screen", [this]() {
      setFullScreen(true);
      return 0;
    });
    fullScreenBack = new TextButton(this, {LCD_W - 55, 8, 52, 33}, "RTN", [this]() {
      setFullScreen(false);
      return 0;
    });
    canvas = lv_canvas_create(getLvObj());
    setFullScreen(false);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    static_assert(AUDIO_SAMPLE_RATE == RM_NES_AUDIO_RATE, "NES sample rate mismatch");
    radiomasterNesClearAudio();
    displayTimer = lv_disp_get_default()->refr_timer;
    oldRefreshPeriod = displayTimer->period;
    lv_timer_set_period(displayTimer, 15);
    nesActive = true;
    audioQueue.stopAll();
    statsStart = lastTick = time_get_ms();
  }

  ~RadiomasterNesPage() override
  {
    if (active) finish();
    free(pixels);
  }

  void checkEvents() override
  {
    if (startRequested) {
      startRequested = false;
      startGame();
    }
    if (!active) {
      Page::checkEvents();
      return;
    }
    if (!nesRfOff()) {
      stop("RF interlock opened");
      return;
    }

    const uint32_t now = time_get_ms();
    const uint32_t elapsed = now - lastTick;
    lastTick = now;
    // Catch up at most one frame, and convert only the frame being displayed.
    phase = std::min<uint32_t>(2999, phase + std::min<uint32_t>(50, elapsed) * 60u);
    if (phase < 1000) return;

    static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "RGB565 needed");
    const int s2 = calibratedAnalogs[adcGetInputOffset(ADC_INPUT_FLEX) + 1];
    const unsigned gain = limit<int>(0, s2 + RESX, 2 * RESX);
    const auto buttons = gamepad();
    while (phase >= 1000) {
      phase -= 1000;
      auto* output = phase < 1000 ? reinterpret_cast<uint16_t*>(pixels) : nullptr;
      const auto count = rm_nes_frame(buttons, output, pcm);
      for (unsigned i = 0; i < count; ++i)
        pcm[i] = int32_t(pcm[i]) * int32_t(gain) / (2 * RESX);
      radiomasterNesQueueAudio(pcm, count);
      ++frames;
    }
    lv_obj_invalidate(canvas);
    if (now - statsStart >= 1000) {
      const auto fps = (frames * 1000 + (now - statsStart) / 2) / (now - statsStart);
      header->setTitle2(std::string(nesVersion) + " | " + std::to_string(fps) + " emu FPS");
      statsStart = now;
      frames = 0;
    }
  }

  void onCancel() override
  {
    if (fullScreen) {
      setFullScreen(false);
      return;
    }
    Page::onCancel();
  }

 protected:
  void doKeyShortcut(event_t) override {}

 private:
  void setFullScreen(bool enabled)
  {
    fullScreen = enabled;
    header->show(!enabled);
    body->show(!enabled);
    fullScreenBack->show(enabled);
    if (enabled)
      lv_group_focus_obj(fullScreenBack->getLvObj());
    const int availableWidth = enabled ? LCD_W : LCD_W - 155;
    const int top = enabled ? 0 : EdgeTxStyles::MENU_HEADER_HEIGHT;
    const int availableHeight = LCD_H - top;
    const int height = std::min(availableWidth * RM_NES_HEIGHT / RM_NES_WIDTH,
                                availableHeight);
    const int width = height * RM_NES_WIDTH / RM_NES_HEIGHT;
    rm_nes_set_video_size(width, height);
    lv_canvas_set_buffer(canvas, pixels, width, height, LV_IMG_CF_TRUE_COLOR);
    lv_obj_align(canvas, LV_ALIGN_CENTER, (availableWidth - LCD_W) / 2, top / 2);
  }

  void message(const char* text)
  {
    status->setText(text);
  }

  void stop(const char* reason)
  {
    if (canvas) {
      setFullScreen(false);
      lv_obj_del(canvas);
      canvas = nullptr;
      body->clear();
      status = new StaticText(body, {12, 12, LCD_W - 24, 45}, reason);
    } else {
      message(reason);
    }
    free(pixels);
    pixels = nullptr;
    finish();
  }

  void finish()
  {
    if (displayTimer) lv_timer_set_period(displayTimer, oldRefreshPeriod);
    radiomasterNesClearAudio();
    rm_nes_close();
    active = false;
    nesActive = false;
  }

  void loadControls()
  {
    FIL file;
    if (f_open(&file, nesControlsPath, FA_READ) != FR_OK) return;
    uint8_t saved[4];
    UINT got = 0;
    bool ok = f_size(&file) == sizeof(saved) &&
              f_read(&file, saved, sizeof(saved), &got) == FR_OK && got == sizeof(saved);
    f_close(&file);
    if (!ok) return;
    unsigned used = 0;
    for (auto key : saved) {
      if (key >= 8 || (used & (1u << key))) return;
      used |= 1u << key;
    }
    memcpy(bindings, saved, sizeof(saved));
  }

  bool saveControls()
  {
    FIL file;
    if (f_open(&file, nesControlsPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    UINT wrote = 0;
    bool ok = f_write(&file, bindings, sizeof(bindings), &wrote) == FR_OK && wrote == sizeof(bindings);
    return f_close(&file) == FR_OK && ok;
  }

  uint8_t bindings[4] = {0, 1, 6, 7};
  unsigned gamepad()
  {
    constexpr int threshold = RESX / 3;
    const int horizontal = calibratedAnalogs[ADC_MAIN_RH];
    const int vertical = calibratedAnalogs[ADC_MAIN_RV];
    static const uint8_t switches[] = {
        switchGetSwitchFromCustomIdx(0), switchGetSwitchFromCustomIdx(1),
        switchGetSwitchFromCustomIdx(2), switchGetSwitchFromCustomIdx(3),
        switchGetSwitchFromCustomIdx(4), switchGetSwitchFromCustomIdx(5)};
    const auto keys = readKeys();
    unsigned buttons = 0;
    if (horizontal < -threshold) buttons |= RM_NES_LEFT;
    if (horizontal > threshold) buttons |= RM_NES_RIGHT;
    if (vertical > threshold) buttons |= RM_NES_UP;
    if (vertical < -threshold) buttons |= RM_NES_DOWN;
    for (unsigned i = 0; i < 4; ++i) {
      const unsigned key = bindings[i];
      const bool pressed = key < 6 ? switchGetPosition(switches[key]) != SWITCH_HW_UP :
                           (keys & (1u << (key == 6 ? KEY_SYS : KEY_MODEL))) != 0;
      if (pressed) buttons |= 1u << i;
    }
    return buttons;
  }

  int16_t pcm[RM_NES_AUDIO_MAX];
  std::string romName;
  StaticText* status = nullptr;
  TextButton* fullScreenBack = nullptr;
  bool startRequested = false;
  bool active = false;
  bool fullScreen = false;
  lv_color_t* pixels = nullptr;
  lv_obj_t* canvas = nullptr;
  lv_timer_t* displayTimer = nullptr;
  uint32_t oldRefreshPeriod = 0;
  uint32_t lastTick = 0;
  uint32_t statsStart = 0;
  unsigned frames = 0;
  unsigned phase = 0;
};

static void run_radiomaster_nes(const std::string&)
{
  new RadiomasterNesPage();
}
