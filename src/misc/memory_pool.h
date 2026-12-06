#ifndef MEMORY_POOL_H
#define MEMORY_POOL_H

struct memory_pool
{
    void *memory;
    uint64_t size;
    volatile uint64_t used;
};

static bool memory_pool_init(struct memory_pool *pool, uint64_t size)
{
    int page_size = getpagesize();
    if (size == 0 || page_size <= 0) return false;

    uint64_t num_pages = size / (uint64_t)page_size;
    uint64_t remainder = size % (uint64_t)page_size;
    if (remainder) num_pages++;

    pool->used = 0;
    pool->size = num_pages * (uint64_t)page_size;
    pool->memory = mmap(0, pool->size + (uint64_t)page_size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (pool->memory == MAP_FAILED) {
        pool->memory = NULL;
        pool->size = 0;
        return false;
    }

    if (mprotect((uint8_t *)pool->memory + pool->size, (size_t)page_size, PROT_NONE) != 0) {
        munmap(pool->memory, pool->size + (uint64_t)page_size);
        pool->memory = NULL;
        pool->size = 0;
        return false;
    }

    return true;
}

static void *memory_pool_push(struct memory_pool *pool, uint64_t size)
{
    if (size > pool->size) return NULL;

    uint64_t used = __atomic_load_n(&pool->used, __ATOMIC_RELAXED);

    for (;;) {
        uint64_t new_used = used + size;

        if (new_used <= pool->size) {
            if (__atomic_compare_exchange_n(&pool->used, &used, new_used, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                return (uint8_t *)pool->memory + used;
            }
        } else {
            if (__atomic_compare_exchange_n(&pool->used, &used, size, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                return pool->memory;
            }
        }
    }
}

#endif
