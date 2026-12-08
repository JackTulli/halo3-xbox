#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    int         bit;   // -1 for auto, else e_language bit 0..11
    const char *code;
    const char *label;
} LauncherLangChoice;

static const LauncherLangChoice k_launcher_languages[] = {
    { -1, "auto",  "Auto (System)" },
    {  0, "en",    "English" },
    {  3, "fr",    "French" },
    {  2, "de",    "German" },
    {  4, "es",    "Spanish" },
    {  5, "es-mx", "Spanish (MX)" },
    {  6, "it",    "Italian" },
    { 10, "pt",    "Portuguese" },
    {  1, "ja",    "Japanese" },
    {  7, "ko",    "Korean" },
    {  8, "zh-tw", "Chinese (Trad.)" },
    {  9, "zh-cn", "Chinese (Simp.)" },
    { 11, "pl",    "Polish" },
};

#define LAUNCHER_LANG_COUNT ((int)(sizeof(k_launcher_languages) / sizeof(k_launcher_languages[0])))
// Default retail Halo 3 populated packs: en, ja, de, fr, es, es-mx, it, ko, zh-tw, pt.
#define LAUNCHER_LANG_DEFAULT_MASK 0x5FFu

static inline int launcher_lang_ieq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

static inline const char *launcher_lang_normalize(const char *raw) {
    if (!raw || !raw[0]) return "auto";
    for (int i = 0; i < LAUNCHER_LANG_COUNT; ++i) {
        if (launcher_lang_ieq(raw, k_launcher_languages[i].code))
            return k_launcher_languages[i].code;
    }
    return "auto";
}

static inline const char *launcher_lang_label(const char *code) {
    const char *norm = launcher_lang_normalize(code);
    for (int i = 0; i < LAUNCHER_LANG_COUNT; ++i) {
        if (strcmp(norm, k_launcher_languages[i].code) == 0)
            return k_launcher_languages[i].label;
    }
    return "Auto (System)";
}

static inline const char *launcher_lang_short_label(const char *code) {
    const char *norm = launcher_lang_normalize(code);
    if (strcmp(norm, "auto") == 0) return "Auto";
    return launcher_lang_label(norm);
}

static inline uint32_t launcher_be32(const unsigned char *b, size_t off) {
    return ((uint32_t)b[off] << 24) | ((uint32_t)b[off + 1] << 16) |
           ((uint32_t)b[off + 2] << 8) | (uint32_t)b[off + 3];
}

static inline int16_t launcher_be16s(const unsigned char *b, size_t off) {
    return (int16_t)(((uint16_t)b[off] << 8) | (uint16_t)b[off + 1]);
}

static inline int launcher_fseek64(FILE *f, uint64_t off) {
#ifdef _WIN32
    return _fseeki64(f, (int64_t)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

// Scans a retail Halo 3 (v11) mainmenu.map for populated language_packs[12] in matg.
// Returns a 12-bit e_language bitmask, or LAUNCHER_LANG_DEFAULT_MASK if unreadable.
static inline unsigned int launcher_scan_map_languages_fp(FILE *f) {
    if (!f) return LAUNCHER_LANG_DEFAULT_MASK;
    unsigned char hdr[0x500];
    if (launcher_fseek64(f, 0) != 0 || fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr))
        return LAUNCHER_LANG_DEFAULT_MASK;
    if (launcher_be32(hdr, 0) != 0x68656164u || launcher_be32(hdr, 4) != 11u)
        return LAUNCHER_LANG_DEFAULT_MASK;
    uint32_t vbase = launcher_be32(hdr, 0x2e8);
    uint32_t mask2 = launcher_be32(hdr, 0x474);
    uint32_t tag_file = launcher_be32(hdr, 0x47c + 16) + mask2;
    uint32_t ih_va = launcher_be32(hdr, 0x10);
    if (ih_va == 0) return LAUNCHER_LANG_DEFAULT_MASK;

    uint64_t ih_off = (uint64_t)tag_file + (uint32_t)(ih_va - vbase);
    unsigned char ih[0x28];
    if (launcher_fseek64(f, ih_off) != 0 || fread(ih, 1, sizeof(ih), f) != sizeof(ih))
        return LAUNCHER_LANG_DEFAULT_MASK;

    uint32_t ngroups = launcher_be32(ih, 0);
    uint32_t g_va = launcher_be32(ih, 4);
    uint32_t ntags = launcher_be32(ih, 8);
    uint32_t t_va = launcher_be32(ih, 12);
    if (ngroups == 0 || ngroups > 1024 || ntags == 0 || ntags > 65536)
        return LAUNCHER_LANG_DEFAULT_MASK;

    int matg_group = -1;
    uint64_t g_off = (uint64_t)tag_file + (uint32_t)(g_va - vbase);
    if (launcher_fseek64(f, g_off) != 0)
        return LAUNCHER_LANG_DEFAULT_MASK;
    for (uint32_t i = 0; i < ngroups; ++i) {
        unsigned char ge[16];
        if (fread(ge, 1, sizeof(ge), f) != sizeof(ge))
            return LAUNCHER_LANG_DEFAULT_MASK;
        if (ge[0] == 'm' && ge[1] == 'a' && ge[2] == 't' && ge[3] == 'g') {
            matg_group = (int)i;
            break;
        }
    }
    if (matg_group < 0) return LAUNCHER_LANG_DEFAULT_MASK;

    uint32_t matg_va = 0;
    uint64_t t_off = (uint64_t)tag_file + (uint32_t)(t_va - vbase);
    if (launcher_fseek64(f, t_off) != 0)
        return LAUNCHER_LANG_DEFAULT_MASK;
    for (uint32_t i = 0; i < ntags; ++i) {
        unsigned char te[8];
        if (fread(te, 1, sizeof(te), f) != sizeof(te))
            return LAUNCHER_LANG_DEFAULT_MASK;
        if ((int)launcher_be16s(te, 0) == matg_group) {
            matg_va = launcher_be32(te, 4);
            break;
        }
    }
    if (matg_va == 0) return LAUNCHER_LANG_DEFAULT_MASK;

    uint64_t lp_off = (uint64_t)tag_file + (uint32_t)(matg_va - vbase) + 0x1bc;
    unsigned char lp[12 * 0x44];
    if (launcher_fseek64(f, lp_off) != 0 || fread(lp, 1, sizeof(lp), f) != sizeof(lp))
        return LAUNCHER_LANG_DEFAULT_MASK;

    unsigned int avail = 0;
    for (int i = 0; i < 12; ++i) {
        int32_t cnt = (int32_t)launcher_be32(lp, (size_t)i * 0x44 + 8);
        int32_t dsz = (int32_t)launcher_be32(lp, (size_t)i * 0x44 + 12);
        if (cnt > 0 && dsz > 0) avail |= (1u << (unsigned)i);
    }
    return avail ? avail : LAUNCHER_LANG_DEFAULT_MASK;
}

static inline int launcher_lang_build_list(unsigned int avail_mask, int *out_indices, int max_out) {
    int n = 0;
    for (int i = 0; i < LAUNCHER_LANG_COUNT && n < max_out; ++i) {
        if (k_launcher_languages[i].bit >= 0 &&
            (avail_mask & (1u << (unsigned)k_launcher_languages[i].bit)) == 0)
            continue;
        out_indices[n++] = i;
    }
    return n;
}

static inline void launcher_ini_trim_span(const char *s, size_t *start, size_t *end) {
    size_t a = *start, b = *end;
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    *start = a;
    *end = b;
}

static inline int launcher_ini_span_ieq(const char *s, size_t a, size_t b, const char *lit) {
    size_t n = strlen(lit);
    if (b - a != n) return 0;
    for (size_t i = 0; i < n; ++i) {
        if (tolower((unsigned char)s[a + i]) != tolower((unsigned char)lit[i])) return 0;
    }
    return 1;
}

// Reads [display] language = <value> from an INI buffer, returning normalized code ("auto" default).
static inline const char *launcher_ini_read_language(const char *buf, size_t len) {
    if (!buf || len == 0) return "auto";
    size_t pos = 0;
    if (len >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF)
        pos = 3;
    int in_display = 0;
    const char *found = "auto";
    while (pos < len) {
        size_t line_start = pos;
        while (pos < len && buf[pos] != '\n') pos++;
        size_t line_end = pos;
        if (pos < len && buf[pos] == '\n') pos++;

        size_t a = line_start, b = line_end;
        launcher_ini_trim_span(buf, &a, &b);
        if (a == b || buf[a] == ';' || buf[a] == '#') continue;
        if (buf[a] == '[') {
            size_t close = a + 1;
            while (close < b && buf[close] != ']') close++;
            size_t sa = a + 1, sb = close;
            launcher_ini_trim_span(buf, &sa, &sb);
            in_display = launcher_ini_span_ieq(buf, sa, sb, "display");
            continue;
        }
        if (!in_display) continue;
        size_t eq = a;
        while (eq < b && buf[eq] != '=') eq++;
        if (eq == b) continue;
        size_t ka = a, kb = eq;
        launcher_ini_trim_span(buf, &ka, &kb);
        if (!launcher_ini_span_ieq(buf, ka, kb, "language")) continue;

        size_t va = eq + 1, vb = b;
        // Strip inline comment preceded by whitespace.
        for (size_t k = va + 1; k < vb; ++k) {
            if ((buf[k] == ';' || buf[k] == '#') && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) {
                vb = k;
                break;
            }
        }
        launcher_ini_trim_span(buf, &va, &vb);
        if (vb > va + 1 && buf[va] == '"' && buf[vb - 1] == '"') { va++; vb--; }
        char val[32];
        size_t vn = vb - va;
        if (vn >= sizeof(val)) vn = sizeof(val) - 1;
        memcpy(val, buf + va, vn);
        val[vn] = 0;
        found = launcher_lang_normalize(val);
    }
    return found;
}

// Updates or inserts `[display] language = <code>` in an INI buffer, preserving comments/formatting.
// Returns output byte length, or 0 on buffer overflow.
static inline size_t launcher_ini_write_language(const char *old_buf, size_t old_len, const char *code,
                                          char *out, size_t out_cap) {
    const char *norm = launcher_lang_normalize(code);
    int use_crlf = 0;
    for (size_t i = 0; i < old_len; ++i) {
        if (old_buf[i] == '\r') { use_crlf = 1; break; }
        if (old_buf[i] == '\n') break;
    }
    const char *nl = use_crlf ? "\r\n" : "\n";
    size_t nl_len = use_crlf ? 2 : 1;

    char new_line[64];
    int nlen = snprintf(new_line, sizeof(new_line), "language = %s%s", norm, nl);
    if (nlen <= 0 || (size_t)nlen >= sizeof(new_line)) return 0;

    if (!old_buf || old_len == 0) {
        int r = snprintf(out, out_cap, "[display]%s%s", nl, new_line);
        return (r > 0 && (size_t)r < out_cap) ? (size_t)r : 0;
    }

    size_t pos = 0;
    int in_display = 0, seen_display = 0;
    size_t found_start = 0, found_end = 0;
    int found = 0;
    size_t insert_at = old_len;

    if (old_len >= 3 && (unsigned char)old_buf[0] == 0xEF &&
        (unsigned char)old_buf[1] == 0xBB && (unsigned char)old_buf[2] == 0xBF)
        pos = 3;

    while (pos < old_len) {
        size_t line_start = pos;
        while (pos < old_len && old_buf[pos] != '\n') pos++;
        size_t line_end = pos;
        if (pos < old_len && old_buf[pos] == '\n') pos++;

        size_t a = line_start, b = line_end;
        launcher_ini_trim_span(old_buf, &a, &b);
        if (a < b && old_buf[a] == '[') {
            size_t close = a + 1;
            while (close < b && old_buf[close] != ']') close++;
            size_t sa = a + 1, sb = close;
            launcher_ini_trim_span(old_buf, &sa, &sb);
            int is_disp = launcher_ini_span_ieq(old_buf, sa, sb, "display");
            if (in_display && !is_disp) {
                insert_at = line_start;
            }
            in_display = is_disp;
            if (is_disp) seen_display = 1;
            continue;
        }
        if (in_display && a < b && old_buf[a] != ';' && old_buf[a] != '#') {
            size_t eq = a;
            while (eq < b && old_buf[eq] != '=') eq++;
            if (eq < b) {
                size_t ka = a, kb = eq;
                launcher_ini_trim_span(old_buf, &ka, &kb);
                if (launcher_ini_span_ieq(old_buf, ka, kb, "language")) {
                    found = 1;
                    found_start = line_start;
                    found_end = pos;
                }
            }
        }
    }

    size_t w = 0;
    if (found) {
        size_t tail = old_len - found_end;
        if (found_start + (size_t)nlen + tail >= out_cap) return 0;
        memcpy(out + w, old_buf, found_start); w += found_start;
        memcpy(out + w, new_line, (size_t)nlen); w += (size_t)nlen;
        memcpy(out + w, old_buf + found_end, tail); w += tail;
        out[w] = 0;
        return w;
    }

    if (seen_display) {
        // Back up before trailing blank lines at the end of [display] section.
        size_t ins = insert_at;
        while (ins > 0 && (old_buf[ins - 1] == '\n' || old_buf[ins - 1] == '\r')) {
            size_t prev = ins - 1;
            if (prev > 0 && old_buf[prev] == '\n' && old_buf[prev - 1] == '\r') prev--;
            size_t scan = prev;
            while (scan > 0 && old_buf[scan - 1] != '\n') scan--;
            size_t sa = scan, sb = prev;
            launcher_ini_trim_span(old_buf, &sa, &sb);
            if (sa == sb) ins = scan;
            else break;
        }
        int need_nl = (ins > 0 && old_buf[ins - 1] != '\n');
        size_t tail = old_len - ins;
        if (ins + (need_nl ? nl_len : 0) + (size_t)nlen + tail >= out_cap) return 0;
        memcpy(out + w, old_buf, ins); w += ins;
        if (need_nl) { memcpy(out + w, nl, nl_len); w += nl_len; }
        memcpy(out + w, new_line, (size_t)nlen); w += (size_t)nlen;
        memcpy(out + w, old_buf + ins, tail); w += tail;
        out[w] = 0;
        return w;
    }

    int need_nl = (old_len > 0 && old_buf[old_len - 1] != '\n');
    char sec[128];
    int slen = snprintf(sec, sizeof(sec), "%s[display]%s%s", nl, nl, new_line);
    if (slen <= 0 || old_len + (need_nl ? nl_len : 0) + (size_t)slen >= out_cap) return 0;
    memcpy(out + w, old_buf, old_len); w += old_len;
    if (need_nl) { memcpy(out + w, nl, nl_len); w += nl_len; }
    memcpy(out + w, sec, (size_t)slen); w += (size_t)slen;
    out[w] = 0;
    return w;
}
