#ifndef GIRI_C_COMMON_BOUNDED_COPY_H
#define GIRI_C_COMMON_BOUNDED_COPY_H

#include <stddef.h>

/*
 * Internal bounded C string copy helper shared by libgirihw and libgirisys.
 *
 * Contract:
 * - When dst != NULL and dst_sz > 0, dst is guaranteed NUL-terminated.
 * - When dst == NULL or dst_sz == 0, performs no memory reads or writes.
 * - When src == NULL (with dst != NULL && dst_sz > 0), sets dst[0] = '\0'.
 * - Never reads src past its NUL byte or past dst_sz - 1 bytes.
 * - Truncates deterministically to dst_sz - 1 bytes when src exceeds capacity.
 */
static inline void giri_bounded_copy(char *dst, size_t dst_sz, const char *src) {
    size_t max_copy;
    size_t i = 0U;

    if (!dst || dst_sz == 0U) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }

    max_copy = dst_sz - 1U;
    while (i < max_copy && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

#endif /* GIRI_C_COMMON_BOUNDED_COPY_H */
