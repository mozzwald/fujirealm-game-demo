/* Use real NIO signatures/constants; only Palm's client diagnostics are stubbed.
 * Native tests validate adapter behavior, not the Palm trap ABI. */
#include "PalmOS.h"
#include "fujinet-nio.h"
UInt16 NioLibClientLastError(void);

#define nioLibName "NioLib"
typedef struct { UInt16 size, abiMajor, abiMinor, implementation; } NioLibVersion;
UInt16 SysLibFind(const char *name, UInt16 *ref);
UInt16 NioLibGetVersion(UInt16 ref, NioLibVersion *version);
#define errNone 0
