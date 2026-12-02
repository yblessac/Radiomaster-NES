#include <atomic>

#include "page.h"
#include "hal/adc_driver.h"
#include "hal/gpio.h"
#include "stm32_gpio.h"
#include "hal/key_driver.h"
#include "os/time.h"
#include "pulses/pulses.h"
#include "radiomaster_nes/nes/nes_session.h"

static constexpr char nesRomPath[] = "/NES/PunchOut.nes";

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
    header->setTitle2("v0.5c");
    if (!nesRfOff()) {
      message("Blocked: turn both RF modules off");
      return;
    }

    FIL file;
    if (f_open(&file, nesRomPath, FA_READ) != FR_OK) {
      message("Cannot open /NES/PunchOut.nes");
      return;
    }
    const auto size = f_size(&file);
    const auto result = size == 262160
                            ? rm_nes_open(readNesRom, &file, size)
                            : RM_NES_UNSUPPORTED;
    const auto closeResult = f_close(&file);
    if (result != RM_NES_OK) {
      switch (result) {
        case RM_NES_UNSUPPORTED: message("Unsupported NTSC mapper 9 ROM"); break;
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
        calloc(RM_NES_WIDTH * RM_NES_HEIGHT, sizeof(lv_color_t)));
    if (!pixels) {
      stop("Insufficient display memory");
      return;
    }
    canvas = lv_canvas_create(body->getLvObj());
    lv_canvas_set_buffer(canvas, pixels, RM_NES_WIDTH, RM_NES_HEIGHT,
                         LV_IMG_CF_TRUE_COLOR);
    lv_obj_align(canvas, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    static_assert(AUDIO_SAMPLE_RATE == RM_NES_AUDIO_RATE, "NES sample rate mismatch");
    radiomasterNesClearAudio();
    displayTimer = lv_disp_get_default()->refr_timer;
    oldRefreshPeriod = displayTimer->period;
    lv_timer_set_period(displayTimer, 15);
    nesActive = true;
    statsStart = lastTick = time_get_ms();
  }

  ~RadiomasterNesPage() override
  {
    if (active) finish();
    free(pixels);
  }

  void checkEvents() override
  {
    if (!active) return;
    if (!nesRfOff()) {
      stop("RF interlock opened");
      return;
    }

    const uint32_t now = time_get_ms();
    const uint32_t elapsed = now - lastTick;
    lastTick = now;
    // Keep fractional time, dropping excess backlog when the GUI falls behind.
    phase = elapsed >= 34 ? 1000 : phase + elapsed * 60;
    if (phase > 1999) phase = 1999;
    if (phase < 1000) return;
    phase -= 1000;

    static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "RGB565 needed");
    const auto count = rm_nes_frame(gamepad(), reinterpret_cast<uint16_t*>(pixels), pcm);
    radiomasterNesQueueAudio(pcm, count);
    lv_obj_invalidate(canvas);
    ++frames;
    if (now - statsStart >= 1000) {
      const auto fps = (frames * 1000 + (now - statsStart) / 2) / (now - statsStart);
      header->setTitle2("v0.5c | " + std::to_string(fps) + " emu FPS");
      statsStart = now;
      frames = 0;
    }
  }

 protected:
  void doKeyShortcut(event_t) override {}

 private:
  void message(const char* text)
  {
    new StaticText(body, {12, 12, 440, 26}, text, COLOR_THEME_PRIMARY1_INDEX,
                   FONT(L));
  }

  void stop(const char* reason)
  {
    if (canvas) lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    finish();
    message(reason);
  }

  void finish()
  {
    if (displayTimer) lv_timer_set_period(displayTimer, oldRefreshPeriod);
    radiomasterNesClearAudio();
    rm_nes_close();
    active = false;
    nesActive = false;
  }

  static unsigned gamepad()
  {
    constexpr int threshold = RESX / 3;
    const int horizontal = calibratedAnalogs[ADC_MAIN_RH];
    const int vertical = calibratedAnalogs[ADC_MAIN_RV];
    const int punch = calibratedAnalogs[ADC_MAIN_LH];
    const auto keys = readKeys();
    unsigned buttons = 0;
    if (horizontal < -threshold) buttons |= RM_NES_LEFT;
    if (horizontal > threshold) buttons |= RM_NES_RIGHT;
    if (vertical > threshold) buttons |= RM_NES_UP;
    if (vertical < -threshold) buttons |= RM_NES_DOWN;
    if (punch > threshold) buttons |= RM_NES_A;
    if (punch < -threshold) buttons |= RM_NES_B;
    if (keys & (1u << KEY_MODEL)) buttons |= RM_NES_START;
    if (keys & (1u << KEY_TELE)) buttons |= RM_NES_SELECT;
    return buttons;
  }

  int16_t pcm[RM_NES_AUDIO_MAX];
  bool active = false;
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
