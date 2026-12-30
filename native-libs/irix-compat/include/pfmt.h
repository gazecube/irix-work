/* SVR4 pfmt(3C) message interface (no message catalogs: the default text is used). */
#ifndef _IRIX_PFMT_H
#define _IRIX_PFMT_H
#include <stdio.h>
/* the numbers of IRIX's own <pfmt.h> */
#define MM_ERROR	0
#define MM_HALT		1
#define MM_WARNING	2
#define MM_INFO		3
#define MM_NOSTD	0x100
#define MM_NOGET	0x200
#define MM_ACTION	0x400
#define MM_NOCONSOLE	0
#define MM_CONSOLE	0x800
/* lfmt only: where a message comes from */
#define MM_HARD		0x1000
#define MM_SOFT		0x2000
#define MM_FIRM		0x4000
#define MM_APPL		0x8000
#define MM_UTIL		0x10000
#define MM_OPSYS	0x20000
#define MAXLABEL	25
int pfmt(FILE *, long, const char *, ...);
int lfmt(FILE *, long, const char *, ...);
char *setcat(const char *);
int setlabel(const char *);
int addsev(int, const char *);
char *gettxt(const char *, const char *);
char *strccpy(char *, const char *);
#endif
