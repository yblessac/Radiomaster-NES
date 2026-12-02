// The menu task produces PCM and the EdgeTX audio task consumes it.
// Protect the ring with EdgeTX's existing audio mutex.
static constexpr unsigned NesAudioCapacity = 2048;
static int16_t nesPcm[NesAudioCapacity];
static unsigned nesRead = 0;
static unsigned nesWrite = 0;
static unsigned nesQueued = 0;
static bool nesPrimed = false;

void radiomasterNesClearAudio()
{
  auto lock = MutexLock::MakeInstance(&audioMutex);
  nesRead = nesWrite = nesQueued = 0;
  nesPrimed = false;
}

void radiomasterNesQueueAudio(const int16_t* samples, unsigned count)
{
  auto lock = MutexLock::MakeInstance(&audioMutex);
  if (count > NesAudioCapacity - nesQueued) return;
  for (unsigned i = 0; i < count; ++i) {
    nesPcm[nesWrite] = samples[i];
    nesWrite = (nesWrite + 1) % NesAudioCapacity;
  }
  nesQueued += count;
}

static int mixRadiomasterNes(AudioBuffer* buffer, unsigned int fade)
{
  auto lock = MutexLock::MakeInstance(&audioMutex);
  if (nesQueued >= 3 * AUDIO_BUFFER_SIZE) nesPrimed = true;
  if (!nesPrimed) return 0;

  const unsigned count = min<unsigned>(nesQueued, AUDIO_BUFFER_SIZE);
  for (unsigned i = 0; i < count; ++i) {
    mixSample(&buffer->data[i], nesPcm[nesRead], fade + 2);
    nesRead = (nesRead + 1) % NesAudioCapacity;
  }
  nesQueued -= count;
  if (count < AUDIO_BUFFER_SIZE) nesPrimed = false;
  return count;
}
