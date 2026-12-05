// Asgard OS shim: included first in every host file (asgard/CMakeLists.txt -include). The Bionic extensions the Android host uses, on glibc
#pragma once
#ifndef __ASSEMBLER__
#include <malloc.h>
// Heap pointer tagging is Bionic's (front_android.c nxhost_main turns it off): glibc never tags, and its mallopt ignores an unknown option
#ifndef M_BIONIC_SET_HEAP_TAGGING_LEVEL
#define M_BIONIC_SET_HEAP_TAGGING_LEVEL (-204)
#define M_HEAP_TAGGING_LEVEL_NONE 0
#endif
#endif
#if !defined(__ASSEMBLER__) && !defined(__cplusplus)
#include <stdbool.h>   // Bionic's headers bring it in; several host files use bool without including it
#endif
