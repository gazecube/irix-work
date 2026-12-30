/*
 * pfmt_print.inc - what pfmt, vpfmt and lfmt print: label, severity, text.  The one version of it, for the libc layer (irixlibc_misc.inc),
 * for programs built from IRIX source (irix_compat.c) and for bsh.  The numbers are those of IRIX's <pfmt.h>.  There are no message
 * catalogues: of "catalogue:number:text" the text is used.
 */
static char pfmt_label[26];                             /* MAXLABEL + 1 */
static struct { int number; char *name; } pfmt_own[16]; /* severities of the program's own (addsev) */

static const char *pfmt_text(const char *f)
{
	const char *c = f ? strchr(f, ':') : 0, *d;

	if (!c)
		return f;
	for (d = c + 1; *d >= '0' && *d <= '9'; d++)
		;
	return d > c + 1 && *d == ':' ? d + 1 : f;
}

static void pfmt_setlabel(const char *label)
{
	snprintf(pfmt_label, sizeof pfmt_label, "%s", label ? label : "");
}

static int pfmt_addsev(int number, const char *name)
{
	unsigned i, k = 16;

	if (number <= 4)
		return -1;
	for (i = 0; i < 16; i++) {
		if (pfmt_own[i].number == number) {
			k = i;
			break;
		}
		if (!pfmt_own[i].number && k == 16)
			k = i;
	}
	if (k == 16)
		return name ? -1 : 0;
	free(pfmt_own[k].name);
	pfmt_own[k].name = name ? strdup(name) : 0;
	pfmt_own[k].number = pfmt_own[k].name ? number : 0;
	return name && !pfmt_own[k].name ? -1 : 0;
}

static int pfmt_print(FILE *f, long flags, const char *fmt, va_list ap)
{
	static const char *const names[] = { "ERROR", "HALT", "WARNING", "INFO" };
	int n = 0, r = 0, s = (int)(flags & 0xff);
	unsigned i;

	if (!(flags & 0x100)) {                         /* MM_NOSTD */
		if (*pfmt_label && !getenv("NOMSGLABEL"))
			n = fprintf(f, "%s: ", pfmt_label);
		if (n >= 0 && !getenv("NOMSGSEVERITY")) {
			const char *name = flags & 0x400 ? "TO FIX" : s < 4 ? names[s] : 0;     /* MM_ACTION */

			for (i = 0; i < 16 && !name; i++)
				if (pfmt_own[i].number == s)
					name = pfmt_own[i].name;
			r = name ? fprintf(f, "%s: ", name) : fprintf(f, "SEV = %d: ", s);
		}
		if (n < 0 || r < 0)
			return -1;
		n += r;
	}
	if (fmt && (r = vfprintf(f, flags & 0x200 ? fmt : pfmt_text(fmt), ap)) < 0)       /* MM_NOGET */
		return -1;
	return n + r * !!fmt;
}
