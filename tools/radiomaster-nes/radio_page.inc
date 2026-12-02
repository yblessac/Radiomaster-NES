#include <atomic>

#include "page.h"
#include "choice.h"
#include "filechoice.h"
#include "hal/adc_driver.h"
#include "hal/gpio.h"
#include "stm32_gpio.h"
#include "hal/key_driver.h"
#include "hal/rotary_encoder.h"
#include "hal/switch_driver.h"
#include "os/time.h"
#include "pulses/pulses.h"
#include "radiomaster_nes/nes/nes_session.h"

static constexpr char nesRomFolder[] = "/NES";
static constexpr char nesVersion[] = "v0.9";

enum class NesInputKind { Button, Key, Axis, Pot, Trim, Switch, Wheel, Unbound };

struct NesSource {
  const char* label;
  NesInputKind kind;
  uint8_t index;
  int8_t value;
};

// Source order is part of the SD settings format.
static constexpr NesSource nesSources[] = {
  {"1", NesInputKind::Button, 0, 0},
  {"2", NesInputKind::Button, 1, 0},
  {"3", NesInputKind::Button, 2, 0},
  {"4", NesInputKind::Button, 3, 0},
  {"5", NesInputKind::Button, 4, 0},
  {"6", NesInputKind::Button, 5, 0},
  {"SYS", NesInputKind::Key, KEY_SYS, 0},
  {"MDL", NesInputKind::Key, KEY_MODEL, 0},
  {"RTN", NesInputKind::Key, KEY_EXIT, 0},
  {"Wheel press", NesInputKind::Key, KEY_ENTER, 0},
  {"PAGE <", NesInputKind::Key, KEY_PAGEUP, 0},
  {"PAGE >", NesInputKind::Key, KEY_PAGEDN, 0},
  {"TELE", NesInputKind::Key, KEY_TELE, 0},
  {"R up", NesInputKind::Axis, ADC_MAIN_RV, 1},
  {"R down", NesInputKind::Axis, ADC_MAIN_RV, -1},
  {"R left", NesInputKind::Axis, ADC_MAIN_RH, -1},
  {"R right", NesInputKind::Axis, ADC_MAIN_RH, 1},
  {"L up", NesInputKind::Axis, ADC_MAIN_LV, 1},
  {"L down", NesInputKind::Axis, ADC_MAIN_LV, -1},
  {"L left", NesInputKind::Axis, ADC_MAIN_LH, -1},
  {"L right", NesInputKind::Axis, ADC_MAIN_LH, 1},
  {"T3 left", NesInputKind::Trim, 0, 0},
  {"T3 right", NesInputKind::Trim, 1, 0},
  {"T1 down", NesInputKind::Trim, 2, 0},
  {"T1 up", NesInputKind::Trim, 3, 0},
  {"T2 down", NesInputKind::Trim, 4, 0},
  {"T2 up", NesInputKind::Trim, 5, 0},
  {"T4 left", NesInputKind::Trim, 6, 0},
  {"T4 right", NesInputKind::Trim, 7, 0},
  {"SA up", NesInputKind::Switch, 0, SWITCH_HW_UP},
  {"SA mid", NesInputKind::Switch, 0, SWITCH_HW_MID},
  {"SA down", NesInputKind::Switch, 0, SWITCH_HW_DOWN},
  {"SB up", NesInputKind::Switch, 1, SWITCH_HW_UP},
  {"SB mid", NesInputKind::Switch, 1, SWITCH_HW_MID},
  {"SB down", NesInputKind::Switch, 1, SWITCH_HW_DOWN},
  {"SC up", NesInputKind::Switch, 2, SWITCH_HW_UP},
  {"SC mid", NesInputKind::Switch, 2, SWITCH_HW_MID},
  {"SC down", NesInputKind::Switch, 2, SWITCH_HW_DOWN},
  {"SD up", NesInputKind::Switch, 3, SWITCH_HW_UP},
  {"SD mid", NesInputKind::Switch, 3, SWITCH_HW_MID},
  {"SD down", NesInputKind::Switch, 3, SWITCH_HW_DOWN},
  {"SE up", NesInputKind::Switch, 4, SWITCH_HW_UP},
  {"SE mid", NesInputKind::Switch, 4, SWITCH_HW_MID},
  {"SE down", NesInputKind::Switch, 4, SWITCH_HW_DOWN},
  {"SF up", NesInputKind::Switch, 5, SWITCH_HW_UP},
  {"SF mid", NesInputKind::Switch, 5, SWITCH_HW_MID},
  {"SF down", NesInputKind::Switch, 5, SWITCH_HW_DOWN},
  {"S1 low", NesInputKind::Pot, 0, -1},
  {"S1 high", NesInputKind::Pot, 0, 1},
  {"S2 low", NesInputKind::Pot, 1, -1},
  {"S2 high", NesInputKind::Pot, 1, 1},
  {"Wheel +", NesInputKind::Wheel, 0, 1},
  {"Wheel -", NesInputKind::Wheel, 0, -1},
  {"None", NesInputKind::Unbound, 0, 0},
};
static constexpr uint8_t nesNone = sizeof(nesSources) / sizeof(nesSources[0]) - 1;
static constexpr const char* nesActions[] = {"A", "B", "Select", "Start", "Up", "Down", "Left", "Right"};
struct NesBindings {
  uint8_t input[8][2] = {{0, nesNone}, {1, nesNone}, {6, nesNone}, {7, nesNone},
                         {13, nesNone}, {14, nesNone}, {15, nesNone}, {16, nesNone}};
};
static constexpr const char* nesControlsPath = "/NES/controls-v2.bin";
static std::atomic<unsigned> nesNavMask{0};
unsigned radiomasterNesNavMask() { return nesNavMask.load(std::memory_order_relaxed); }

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

class NesControlsPage : public Page
{
 public:
  NesControlsPage(NesBindings& config, std::function<void()> save)
      : Page(ICON_RADIO_TOOLS, PAD_ZERO)
  {
    header->setTitle("NES controls");
    new StaticText(body, {85, 2, 150, 25}, "Input 1");
    new StaticText(body, {275, 2, 150, 25}, "Input 2");
    for (unsigned i = 0; i < 8; ++i) {
      const coord_t y = 30 + i * 36;
      new StaticText(body, {8, y, 72, 32}, nesActions[i]);
      for (unsigned slot = 0; slot < 2; ++slot) {
        auto* field = new Choice(body, {coord_t(84 + slot * 188), y, 180, 32},
            0, nesNone, [&config, i, slot]() { return config.input[i][slot]; },
            [&config, i, slot, save](int id) { config.input[i][slot] = id; save(); },
            nesActions[i]);
        field->setTextHandler([](int id) { return std::string(nesSources[id].label); });
      }
    }
  }
};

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
    new TextButton(body, {170, 58, 160, 36}, "Controls", [this]() {
      new NesControlsPage(bindings, [this]() {
        if (!saveControls()) message("Controls active; SD save failed");
      });
      return 0;
    });
    status = new StaticText(body, {12, 110, LCD_W - 24, 42},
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
    std::string guide;
    for (unsigned i = 0; i < 8; ++i) {
      guide = std::string(nesActions[i]) + ":";
      for (auto id : bindings.input[i]) {
        if (id != nesNone) guide += std::string(" ") + nesSources[id].label;
      }
      new StaticText(body, {guideX, coord_t(i * 27), guideWidth, 27}, guide);
    }
    new TextButton(body, {guideX, 216, guideWidth - 10, 36}, "Full screen", [this]() {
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
    unsigned mask = 0;
    for (const auto& action : bindings.input)
      for (auto id : action)
        if (nesSources[id].kind == NesInputKind::Key) mask |= 1u << nesSources[id].index;
    nesNavMask = mask;
    previousWheel = rotaryEncoderGetValue();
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
    nesNavMask = 0;
  }

  void loadControls()
  {
    FIL file;
    UINT got = 0;
    const auto result = f_open(&file, nesControlsPath, FA_READ);
    if (result == FR_OK) {
      NesBindings saved;
      bool ok = f_size(&file) == sizeof(saved) &&
                f_read(&file, &saved, sizeof(saved), &got) == FR_OK && got == sizeof(saved);
      f_close(&file);
      if (!ok) return;
      for (const auto& action : saved.input)
        for (auto id : action)
          if (id > nesNone) return;
      bindings = saved;
    } else if (result == FR_NO_FILE && f_open(&file, "/NES/controls.bin", FA_READ) == FR_OK) {
      uint8_t legacy[4];
      bool ok = f_size(&file) == sizeof(legacy) &&
                f_read(&file, legacy, sizeof(legacy), &got) == FR_OK && got == sizeof(legacy);
      f_close(&file);
      if (!ok) return;
      for (auto id : legacy) if (id >= 8) return;
      for (unsigned i = 0; i < 4; ++i) bindings.input[i][0] = legacy[i];
    }
  }

  bool saveControls()
  {
    FIL file;
    if (f_open(&file, nesControlsPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    UINT wrote = 0;
    bool ok = f_write(&file, &bindings, sizeof(bindings), &wrote) == FR_OK && wrote == sizeof(bindings);
    return f_close(&file) == FR_OK && ok;
  }

  NesBindings bindings;
  rotenc_t previousWheel = 0;
  unsigned gamepad()
  {
    const auto keys = readKeys();
    const auto trims = readTrims();
    const auto wheel = rotaryEncoderGetValue();
    const int32_t delta = int32_t(uint32_t(wheel) - uint32_t(previousWheel));
    previousWheel = wheel;
    static const uint8_t buttons[] = {
        switchGetSwitchFromCustomIdx(0), switchGetSwitchFromCustomIdx(1),
        switchGetSwitchFromCustomIdx(2), switchGetSwitchFromCustomIdx(3),
        switchGetSwitchFromCustomIdx(4), switchGetSwitchFromCustomIdx(5)};
    auto pressed = [&](const NesSource& source) -> bool {
      switch (source.kind) {
        case NesInputKind::Button: return switchGetPosition(buttons[source.index]) == SWITCH_HW_DOWN;
        case NesInputKind::Key: return keys & (1u << source.index);
        case NesInputKind::Trim: return trims & (1u << source.index);
        case NesInputKind::Switch: return switchGetPosition(source.index) == source.value;
        case NesInputKind::Wheel: return source.value > 0 ? delta > 0 : delta < 0;
        case NesInputKind::Axis: return calibratedAnalogs[source.index] * source.value > RESX / 3;
        case NesInputKind::Pot:
          return calibratedAnalogs[adcGetInputOffset(ADC_INPUT_FLEX) + source.index] * source.value > RESX / 3;
        default: return false;
      }
    };
    unsigned pad = 0;
    for (unsigned i = 0; i < 8; ++i)
      for (auto id : bindings.input[i])
        if (pressed(nesSources[id])) { pad |= 1u << i; break; }
    return pad;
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
