#ifndef TEST_PALMOS_H
#define TEST_PALMOS_H
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef uint8_t UInt8;
typedef uint16_t UInt16;
typedef uint32_t UInt32;
typedef int32_t Int32;
typedef int16_t Int16;
#define false 0
#define MemSet(p, n, v) memset(p, v, n)
#define StrCopy strcpy
#define StrCat strcat
#define StrPrintF sprintf
Int16 PrefGetAppPreferences(UInt32 creator, UInt16 id, void *out, UInt16 *size, int saved);
UInt32 TimGetTicks(void);
UInt16 SysTicksPerSecond(void);
void SysTaskDelay(UInt32 ticks);
void EvtResetAutoOffTimer(void);
#endif
