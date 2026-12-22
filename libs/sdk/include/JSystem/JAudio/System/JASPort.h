#ifndef JAUDIO_JASPORT_H
#define JAUDIO_JASPORT_H

// What JASHeapCtrl.h needs under GCC (the Wii port). Kept here so that no line of that header,
// whose asserts compile __LINE__ in, has to move.

// GCC requires its own size_t for class operator new/delete; MWCC has no __SIZE_TYPE__ (u32 there).
#ifndef __SIZE_TYPE__
#define __SIZE_TYPE__ u32
#endif

// GCC needs `typename` before a dependent Lock; MWCC rejects it there.
#ifdef __MWERKS__
#define JAS_TYPENAME
#else
#define JAS_TYPENAME typename
#include "JSystem/JKernel/JKRHeap.h"
namespace JASKernel { JKRHeap *getSystemHeap(); }
#endif

#endif
