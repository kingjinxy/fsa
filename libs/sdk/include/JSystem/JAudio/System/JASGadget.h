#ifndef JAUDIO_JASGADGET_H
#define JAUDIO_JASGADGET_H

#include <string.h>
#include "JSystem/JUtility/JUTDbg.h"

// A hacky workaorund to have the correct string in the assert(only for JAUSectionHeap)
#ifdef JAUSECTIONHEAP_FIX
#define NULL_CHECK() \
    JUT_ASSERT(sInstance == 0L)
#else
#define NULL_CHECK() \
    JUT_ASSERT(sInstance == 0)
#endif

template <class T>
class JASGlobalInstance
{
public:
    JASGlobalInstance(T* inst) {
        sInstance = inst;
    }
    JASGlobalInstance(bool param_1)
    {
        if (param_1)
        {
            NULL_CHECK();
            sInstance = (T *)this;
        }
    }

    ~JASGlobalInstance()
    {
        if (sInstance == (T *)this)
        {
            sInstance = NULL;
        }
    }

    static T *getInstance() { return sInstance; }

    static T *sInstance;
};

#ifndef __MWERKS__
// GCC: one template definition, merged at link. MWCC: the DECL_WEAK lines in the .cpp files.
template <class T>
T *JASGlobalInstance<T>::sInstance;
#endif
#line 44

template <class T>
class JASPtrTable
{
public:
    JASPtrTable(T **table, u32 size)
    {
        mTable = table;
        mSize = size;
        memset(mTable, 0, size * 4);
    }
    T *get(u32 index)
    {
        if (index >= mSize)
            return NULL;
        return mTable[index];
    }
    T *get(u32 index) const
    {
        if (index >= mSize)
            return NULL;

        return mTable[index];
    }
    void set(u32 index, T *value)
    {
        JUT_ASSERT(index < mSize);
        mTable[index] = value;
    }

private:
    T **mTable;
    u32 mSize;
};

template <class T, size_t N>
class JASPtrArray : public JASPtrTable<T>
{
public:
    JASPtrArray() : JASPtrTable<T>(mArray, N) {}

private:
    T *mArray[N];
};

// Singly linked pointer list (SMG's JASGadget.hpp; JASBasicInst and
// JASDrumSet::TPerc keep their effects in one, appendEffect at 0x8002E6E8).
template <typename T>
class JASPtrListAdaptor
{
public:
    JASPtrListAdaptor(T *data) : mNext(NULL), mData(data) {}

    JASPtrListAdaptor<T> *getNext() const { return mNext; }
    T *get() const { return mData; }

    /* 0x0 */ JASPtrListAdaptor<T> *mNext;
    /* 0x4 */ T *mData;
};

template <typename T>
class JASPtrList
{
public:
    JASPtrList() : mList(NULL) {}

    bool isEmpty() const { return mList == NULL; }
    JASPtrListAdaptor<T> *begin() const { return mList; }

    /* 0x0 */ JASPtrListAdaptor<T> *mList;
};

#endif /* JAUDIO_JASGADGET_H */
