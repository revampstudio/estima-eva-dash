/* dtc.c - see dtc.h. The table's format is described in tools/gen_dtc.py: a sorted array of codes,
 * and each meaning as a list of word numbers ending in a zero byte. */
#include "dtc.h"
#include "dtc_table.c"          /* generated: s_code, s_block, s_data, s_word_at, s_words */

unsigned dtc_count(void) { return DTC_COUNT; }
uint16_t dtc_code_at(unsigned i) { return i < DTC_COUNT ? s_code[i] : 0; }

bool dtc_lookup(uint16_t code, char *buf, size_t n)
{
    unsigned lo = 0, hi = DTC_COUNT;
    while (lo < hi) {                                   /* binary search for the code */
        unsigned mid = (lo + hi) / 2;
        if (s_code[mid] < code) lo = mid + 1; else hi = mid;
    }
    if (lo >= DTC_COUNT || s_code[lo] != code || n == 0) return false;

    const uint8_t *p = s_data + s_block[lo / DTC_BLOCK];
    for (unsigned skip = lo % DTC_BLOCK; skip; skip--) {    /* step over the meanings before it in its block */
        while (*p) p += (*p & 0x80) ? 2 : 1;
        p++;
    }
    size_t len = 0;
    while (*p) {
        unsigned w;
        if (*p & 0x80) { w = (((unsigned)(p[0] & 0x7F) << 8) | p[1]) + 128u; p += 2; }
        else           { w = *p++; }
        if (w - 1 >= DTC_WORDS) break;
        if (len && len + 1 < n) buf[len++] = ' ';
        for (const char *s = s_words + s_word_at[w - 1]; *s && len + 1 < n; s++) buf[len++] = *s;
    }
    buf[len] = '\0';
    return true;
}
