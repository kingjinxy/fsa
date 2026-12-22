// Engine members the port's link needs that no built source defines. None is in main.dol (the
// original linker stripped them, or never needed them), so nothing calls them.
#include "JSystem/JKernel/JKRFileCache.h"
#include "JSystem/JKernel/JKRThread.h"
#include "JSystem/JMessage/data.h"
#include "JSystem/JSupport/JSUStream.h"

void JKRThreadSwitch::draw(JKRThreadName_ *) {}
JKRThreadSwitch::~JKRThreadSwitch() {}
void JSUOutputStream::_0C() {}
char *JKRFileCache::getDvdPathName(const char *) const { return 0; }

// The message files' magic words (main.dol, .sdata2 0x8053B6B8).
const int JMessage::data::ga4cSignature = 'MESG';
const int JMessage::data::ga4cSignature_color = 'MGCL';
