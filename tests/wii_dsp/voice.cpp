// Built with the game's headers: one PCM16 voice through JAudio's own channel code.
#include "JSystem/JAudio/System/JASDsp.h"
#include "JSystem/JAudio/System/JASWaveInfo.h"

extern "C" void voice_boot(void (*request)(void *)) { JASDsp::boot(request); }

extern "C" void voice_init() { JASDsp::initBuffer(); }

// format: 0 = ADPCM (9 bytes per 16 samples), 3 = PCM16
extern "C" void voice_setup(u8 format, u32 aramAddress, u32 samples) {
    JASDsp::TChannel *ch = JASDsp::getDSPHandle(0);
    ch->init();
    JASWaveInfo wave;
    wave._00 = format;
    wave._10 = 0; // no loop
    wave._1c = samples;
    ch->setWaveInfo(wave, aramAddress, 0);
    ch->setPitch(0x1000);
    for (u32 i = 0; i < 6; i++) {
        ch->setBusConnect(i, i == 0 ? 1 : 0);
        ch->setMixerInitVolume(i, i == 0 ? 0x4000 : 0);
    }
    ch->playStart();
    ch->flush();
}

extern "C" void voice_frame(u32 subframes, s16 *left, s16 *right) { JASDsp::syncFrame(subframes, (u32)left, (u32)right); }
extern "C" void voice_release(u32 group) { JASDsp::releaseHalt(group); }
extern "C" void voice_finish(u16 mail) { JASDsp::finishWork(mail); }

// What JASDSPInterface needs from the rest of the game.
class JKRHeap;
class JKRSolidHeap;
JKRSolidHeap *JASDram;
extern "C" void *memalign(__SIZE_TYPE__, __SIZE_TYPE__);
void *operator new[](__SIZE_TYPE__ n, JKRHeap *, int) { return memalign(32, n); }
namespace JASCalc {
void bzero(void *p, u32 n) { __builtin_memset(p, 0, n); }
}
