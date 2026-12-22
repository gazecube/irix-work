/* native build of the IRIX libgen sources: single-byte locale view of libc's _wchar.h */
#ifndef __WCHAR_H_
#define __WCHAR_H_
#include <wchar.h>
typedef long __psint_t;
#define H_EUCMASK 0x8080
#define H_P00 0
#define H_P11 0x8080
#define H_P01 0x0080
#define H_P10 0x8000
#define EUCMASK 0x30000000
#define P00 0
#define P11 0x30000000
#define P01 0x10000000
#define P10 0x20000000
#define SS2 0x8e
#define SS3 0x8f
#define multibyte 0
#define eucw1 1
#define eucw2 1
#define eucw3 1
#define scrw1 1
#define scrw2 1
#define scrw3 1
#define _mbyte 1
#endif
