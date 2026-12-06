#ifndef TS_H
#define TS_H

static struct memory_pool g_temp_storage;

static bool ts_init(uint64_t size)
{
    return memory_pool_init(&g_temp_storage, size);
}

static inline void ts_assert_within_bounds(uint64_t size)
{
    if (size > g_temp_storage.size) {
        fprintf(stderr, "fatal error: temporary_storage exceeded amount of allocated memory. requested %llu, but allocated size is %llu\n",
                (unsigned long long)size, (unsigned long long)g_temp_storage.size);
        exit(EXIT_FAILURE);
    }
}

static inline uint64_t ts_align(uint64_t used, uint64_t align)
{
    assert(align > 0 && (align & (align - 1)) == 0);

    uintptr_t ptr   = (uintptr_t)((uint8_t *)g_temp_storage.memory + used);
    uintptr_t a_ptr = (uintptr_t)align;
    uintptr_t mod   = ptr & (a_ptr - 1);

    if (mod != 0) ptr += a_ptr - mod;

    return (uint64_t)(ptr - (uintptr_t)g_temp_storage.memory);
}

#define ts_alloc_list(elem_type, elem_count) \
    ts_alloc_aligned(__alignof__(elem_type), sizeof(elem_type) * (elem_count))

static inline void *ts_alloc_aligned(uint64_t alignment, uint64_t size)
{
    uint64_t used = __atomic_load_n(&g_temp_storage.used, __ATOMIC_RELAXED);

    for (;;) {
        uint64_t aligned = ts_align(used, alignment);
        uint64_t new_used = aligned + size;

        if (__atomic_compare_exchange_n(&g_temp_storage.used, &used, new_used, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
            ts_assert_within_bounds(new_used);
            return (uint8_t *)g_temp_storage.memory + aligned;
        }
    }
}

static inline void *ts_alloc_unaligned(uint64_t size)
{
    uint64_t used = __atomic_fetch_add(&g_temp_storage.used, size, __ATOMIC_RELAXED);
    ts_assert_within_bounds(used + size);
    return (uint8_t *)g_temp_storage.memory + used;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static inline void *ts_expand(void *ptr, uint64_t old_size, uint64_t increment)
{
    if (ptr) {
        uint64_t cur_used = __atomic_load_n(&g_temp_storage.used, __ATOMIC_RELAXED);
        if ((uint8_t *)ptr + old_size == (uint8_t *)g_temp_storage.memory + cur_used) {
            uint64_t used = __atomic_fetch_add(&g_temp_storage.used, increment, __ATOMIC_RELAXED);
            ts_assert_within_bounds(used + increment);
        } else {
            void *new_ptr = ts_alloc_unaligned(old_size + increment);
            memcpy(new_ptr, ptr, old_size);
            ptr = new_ptr;
        }
    } else {
        ptr = ts_alloc_unaligned(increment);
    }

    return ptr;
}
#pragma clang diagnostic pop

static inline void *ts_resize(void *ptr, uint64_t old_size, uint64_t new_size)
{
    uint64_t cur_used = __atomic_load_n(&g_temp_storage.used, __ATOMIC_RELAXED);
    if ((uint8_t *)ptr + old_size == (uint8_t *)g_temp_storage.memory + cur_used) {
        if (new_size > old_size) {
            uint64_t diff = new_size - old_size;
            uint64_t used = __atomic_fetch_add(&g_temp_storage.used, diff, __ATOMIC_RELAXED);
            ts_assert_within_bounds(used + diff);
        } else if (new_size < old_size) {
            __atomic_fetch_sub(&g_temp_storage.used, old_size - new_size, __ATOMIC_RELAXED);
        }
        return ptr;
    }

    if (new_size <= old_size) {
        return ptr;
    }

    void *new_ptr = ts_alloc_unaligned(new_size);
    memcpy(new_ptr, ptr, old_size);
    return new_ptr;
}

static inline void ts_reset(void)
{
    __atomic_store_n(&g_temp_storage.used, 0, __ATOMIC_RELAXED);
}

#endif
