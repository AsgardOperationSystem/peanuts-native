// Asgard OS shim: glibc's <sys/auxv.h> brings in <elf.h>, whose Elf64_* types clash with the host's own (dm/host/dm.h); Bionic's does not.
// The same declarations without it: getauxval, AT_HWCAP / AT_HWCAP2, and the HWCAP_* bits
#pragma once
#ifndef _SYS_AUXV_H
#define _SYS_AUXV_H 1
#include <bits/hwcap.h>
#ifndef AT_HWCAP
#define AT_HWCAP 16
#endif
#ifndef AT_HWCAP2
#define AT_HWCAP2 26
#endif
#ifdef __cplusplus
extern "C"
#endif
unsigned long int getauxval(unsigned long int type);
#endif
