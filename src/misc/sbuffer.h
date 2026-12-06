#ifndef SBUFFER_H
#define SBUFFER_H

struct buf_hdr
{
    int len;
    int cap;
    char buf[];
};

#define buf__hdr(b) ((struct buf_hdr *)((char *)(b) - offsetof(struct buf_hdr, buf)))
#define buf__should_grow(b, n) (buf_len(b) + (n) > buf_cap(b))
#define buf__fit(b, n) (buf__should_grow(b, n) ? ((b) = buf__grow_f(b, buf_len(b) + (n), sizeof(*(b)))) : 0)

#define buf_len(b) ((b) ? buf__hdr(b)->len : 0)
#define buf_cap(b) ((b) ? buf__hdr(b)->cap : 0)
#define buf_push(b, x) (buf__fit(b, 1), (b)[buf_len(b)] = (x), buf__hdr(b)->len++)
#define buf_del(b, x) (((b) && buf_len(b) > 0) ? ((b)[(x)] = (b)[buf_len(b)-1], buf__hdr(b)->len--) : 0)
#define buf_free(b) do { if (b) { free(buf__hdr(b)); (b) = NULL; } } while (0)

static void *buf__grow_f(const void *buf, int new_len, int elem_size)
{
    int new_cap = max(1 + 2 * buf_cap(buf), new_len);
    size_t new_size = offsetof(struct buf_hdr, buf) + (size_t)new_cap * (size_t)elem_size;
    struct buf_hdr *new_hdr = realloc(buf ? buf__hdr(buf) : NULL, new_size);
    if (!new_hdr) {
        fprintf(stderr, "fatal error: out of memory allocating buffer of %zu bytes\n", new_size);
        exit(EXIT_FAILURE);
    }
    new_hdr->cap = new_cap;
    if (!buf) {
        new_hdr->len = 0;
    }
    return new_hdr->buf;
}

#define ts_buf__hdr(b) ((struct buf_hdr *)((char *)(b) - offsetof(struct buf_hdr, buf)))
#define ts_buf__should_grow(b, n) (ts_buf_len(b) + (n) > ts_buf_cap(b))
#define ts_buf__fit(b, n) (ts_buf__should_grow(b, n) ? ((b) = ts_buf__grow_f(b, ts_buf_len(b) + (n), sizeof(*(b)))) : 0)

#define ts_buf_len(b) ((b) ? ts_buf__hdr(b)->len : 0)
#define ts_buf_cap(b) ((b) ? ts_buf__hdr(b)->cap : 0)
#define ts_buf_push(b, x) (ts_buf__fit(b, 1), (b)[ts_buf_len(b)] = (x), ts_buf__hdr(b)->len++)
#define ts_buf_del(b, x) (((b) && ts_buf_len(b) > 0) ? ((b)[(x)] = (b)[ts_buf_len(b)-1], ts_buf__hdr(b)->len--) : 0)

static void *ts_buf__grow_f(const void *buf, int new_len, int elem_size)
{
    struct buf_hdr *new_hdr;
    int old_cap = ts_buf_cap(buf);
    int new_cap = max(1 + 2 * old_cap, new_len);
    size_t old_size = offsetof(struct buf_hdr, buf) + (size_t)old_cap * (size_t)elem_size;
    size_t new_size = offsetof(struct buf_hdr, buf) + (size_t)new_cap * (size_t)elem_size;

    if (buf) {
        struct buf_hdr *old_hdr = ts_buf__hdr(buf);
        uint64_t cur_used = __atomic_load_n(&g_temp_storage.used, __ATOMIC_RELAXED);
        if ((uint8_t *)old_hdr + old_size == (uint8_t *)g_temp_storage.memory + cur_used) {
            size_t delta = new_size - old_size;
            uint64_t used = __atomic_fetch_add(&g_temp_storage.used, delta, __ATOMIC_RELAXED);
            ts_assert_within_bounds(used + delta);
            new_hdr = old_hdr;
        } else {
            new_hdr = ts_alloc_aligned(8, new_size);
            memcpy(new_hdr, old_hdr, offsetof(struct buf_hdr, buf) + (size_t)old_hdr->len * (size_t)elem_size);
        }
    } else {
        new_hdr = ts_alloc_aligned(8, new_size);
        new_hdr->len = 0;
    }

    new_hdr->cap = new_cap;
    return new_hdr->buf;
}

#endif
