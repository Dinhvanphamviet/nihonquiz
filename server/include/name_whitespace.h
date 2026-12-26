#ifndef NQ_NAME_WHITESPACE_H
#define NQ_NAME_WHITESPACE_H

#include <stdbool.h>
#include <stdint.h>

/** Các ký tự được trim ở hai đầu tên hiển thị và tên chủ đề, gồm cả BOM. */
static inline bool name_whitespace(uint32_t c)
{
    return (c >= 9 && c <= 13) || c == 32 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a)
        || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000 || c == 0xfeff;
}

#endif
