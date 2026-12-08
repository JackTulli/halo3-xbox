/*
XBOX_WIDE.C

The wide-character functions nxdk declares but does not implement: in its
runtime (lib/xboxrt/libc_extensions: wctype_ext_.c, wchar.c) each of these
is a body that only asserts. The game links twenty-six of them, and calls
some from its very first frames (its case-blind string compare, csstricmp,
goes through towlower: the ninth test disc stopped there). They are defined
here, where the linker finds them before the library.

The console has one locale, the C library's "C": a wide character is its
code, a multibyte character is one byte (codes 0 to 255), and case mapping
covers the ASCII letters only, as the Xbox 360's C runtime did in that
locale. The classification also knows Latin-1's letters and spaces.
*/

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#ifndef EILSEQ
#define EILSEQ EINVAL
#endif

/* ---------- classification */

int iswdigit(wint_t wc)
{
	return wc >= '0' && wc <= '9';
}

int iswxdigit(wint_t wc)
{
	return iswdigit(wc) || (wc >= 'a' && wc <= 'f') || (wc >= 'A' && wc <= 'F');
}

int iswupper(wint_t wc)
{
	return (wc >= 'A' && wc <= 'Z') || (wc >= 0xC0 && wc <= 0xDE && wc != 0xD7);
}

int iswlower(wint_t wc)
{
	return (wc >= 'a' && wc <= 'z') || (wc >= 0xDF && wc <= 0xFF && wc != 0xF7);
}

int iswalpha(wint_t wc)
{
	return iswupper(wc) || iswlower(wc) || wc == 0xAA || wc == 0xB5 || wc == 0xBA;
}

int iswblank(wint_t wc)
{
	return wc == ' ' || wc == '\t';
}

int iswspace(wint_t wc)
{
	return wc == ' ' || (wc >= '\t' && wc <= '\r') || wc == 0x85 || wc == 0xA0;
}

int iswcntrl(wint_t wc)
{
	return wc < 0x20 || (wc >= 0x7F && wc <= 0x9F);
}

int iswprint(wint_t wc)
{
	return wc != WEOF && !iswcntrl(wc);
}

int iswpunct(wint_t wc)
{
	if (wc < 0x80)
		return wc > ' ' && wc < 0x7F && !iswalpha(wc) && !iswdigit(wc);
	return wc <= 0xFF && wc > 0xA0 && !iswalpha(wc);
}

wint_t towlower(wint_t wc)
{
	return wc >= 'A' && wc <= 'Z' ? wc + ('a' - 'A') : wc;
}

wint_t towupper(wint_t wc)
{
	return wc >= 'a' && wc <= 'z' ? wc - ('a' - 'A') : wc;
}

/* ---------- one byte, one wide character */

wint_t btowc(int c)
{
	/* (-1 is EOF) */
	return c == -1 ? WEOF : (wint_t)(unsigned char)c;
}

int wctob(wint_t c)
{
	return c <= 0xFF ? (int)c : -1;
}

size_t mbrtowc(wchar_t *pwc, const char *s, size_t n, mbstate_t *ps)
{
	(void)ps;
	if (!s)
		return 0;
	if (!n)
		return (size_t)-2;
	if (pwc)
		*pwc = (wchar_t)(unsigned char)*s;
	return *s ? 1 : 0;
}

size_t mbrlen(const char *s, size_t n, mbstate_t *ps)
{
	return mbrtowc(NULL, s, n, ps);
}

size_t wcrtomb(char *s, wchar_t wc, mbstate_t *ps)
{
	(void)ps;
	if (!s)
		return 1;
	if ((unsigned long)wc > 0xFF)
	{
		errno = EILSEQ;
		return (size_t)-1;
	}
	*s = (char)wc;
	return 1;
}

int wcrtomb_s(size_t *retval, char *s, size_t ssz, wchar_t wc, mbstate_t *ps)
{
	(void)ps;
	if (retval)
		*retval = (size_t)-1;
	if (!s)
	{
		if (retval)
			*retval = 1;
		return 0;
	}
	if (!ssz)
		return EINVAL;
	if ((unsigned long)wc > 0xFF)
	{
		*s = 0;
		return EILSEQ;
	}
	*s = (char)wc;
	if (retval)
		*retval = 1;
	return 0;
}

size_t mbsrtowcs(wchar_t *dest, const char **src, size_t len, mbstate_t *ps)
{
	const char *from;
	size_t count = 0;

	(void)ps;
	if (!src || !*src)
		return 0;
	from = *src;
	if (!dest)
		return strlen(from);
	while (count < len)
	{
		dest[count] = (wchar_t)(unsigned char)*from;
		if (!*from)
		{
			*src = NULL;
			return count;
		}
		from++;
		count++;
	}
	*src = from;
	return count;
}

/* ---------- numbers from wide text: the number's characters are ASCII, so
its start is copied to bytes and the C library's own conversions read it */

#define NUMBER_TEXT 128

static void number_text(const wchar_t *text, char *out)
{
	size_t length = 0;

	while (length < NUMBER_TEXT - 1 && text[length] && (unsigned long)text[length] < 0x80)
	{
		out[length] = (char)text[length];
		length++;
	}
	out[length] = 0;
}

#define WIDE_NUMBER(type, name, call) \
	type name \
	{ \
		char text[NUMBER_TEXT], *end = text; \
		type value; \
		number_text(nptr, text); \
		value = call; \
		if (endptr) \
			*endptr = (wchar_t *)nptr + (end - text); \
		return value; \
	}

WIDE_NUMBER(long, wcstol(const wchar_t *nptr, wchar_t **endptr, int base), strtol(text, &end, base))
WIDE_NUMBER(long long, wcstoll(const wchar_t *nptr, wchar_t **endptr, int base), strtoll(text, &end, base))
WIDE_NUMBER(unsigned long, wcstoul(const wchar_t *nptr, wchar_t **endptr, int base), strtoul(text, &end, base))
WIDE_NUMBER(unsigned long long, wcstoull(const wchar_t *nptr, wchar_t **endptr, int base), strtoull(text, &end, base))
WIDE_NUMBER(double, wcstod(const wchar_t *nptr, wchar_t **endptr), strtod(text, &end))
WIDE_NUMBER(float, wcstof(const wchar_t *nptr, wchar_t **endptr), strtof(text, &end))
WIDE_NUMBER(long double, wcstold(const wchar_t *nptr, wchar_t **endptr), strtold(text, &end))
