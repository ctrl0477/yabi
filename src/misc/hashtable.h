#ifndef HASHTABLE_H
#define HASHTABLE_H

#define TABLE_HASH_FUNC(name) unsigned long name(void *key)
typedef TABLE_HASH_FUNC(table_hash_func);

#define TABLE_COMPARE_FUNC(name) int name(void *key_a, void *key_b)
typedef TABLE_COMPARE_FUNC(table_compare_func);

struct bucket
{
    void *key;
    void *value;
    struct bucket *next;
};
struct table
{
    int count;
    int capacity;
    float max_load;
    table_hash_func *hash;
    table_compare_func *cmp;
    struct bucket **buckets;
};

void table_init(struct table *table, int capacity, table_hash_func hash, table_compare_func cmp);
void table_free(struct table *table);

#define table_add(table, key, value) _table_add(table, (key), sizeof(*(key)), value)
void _table_add(struct table *table, void *key, int key_size, void *value);
void table_remove(struct table *table, void *key);
void *table_find(struct table *table, void *key);

#define table_for(it, table, code) \
    for (int _tbl_i = 0; _tbl_i < (table).capacity; ++_tbl_i) { \
        for (struct bucket *_tbl_bucket = (table).buckets[_tbl_i]; _tbl_bucket; _tbl_bucket = _tbl_bucket->next) { \
            if (!_tbl_bucket->value) continue; \
            it = _tbl_bucket->value; \
            code; \
        } \
    }

#endif

#ifdef HASHTABLE_IMPLEMENTATION
void table_init(struct table *table, int capacity, table_hash_func hash, table_compare_func cmp)
{
    if (capacity <= 0) capacity = 16;

    table->count = 0;
    table->capacity = capacity;
    table->max_load = 0.75f;
    table->hash = hash;
    table->cmp = cmp;
    table->buckets = calloc((size_t)capacity, sizeof(struct bucket *));
    if (!table->buckets) {
        fprintf(stderr, "fatal error: out of memory allocating hash table buckets\n");
        exit(EXIT_FAILURE);
    }
}

void table_free(struct table *table)
{
    if (!table->buckets) return;

    for (int i = 0; i < table->capacity; ++i) {
        struct bucket *next, *bucket = table->buckets[i];
        while (bucket) {
            next = bucket->next;
            free(bucket->key);
            free(bucket);
            bucket = next;
        }
    }

    free(table->buckets);
    table->buckets = NULL;
    table->count = 0;
    table->capacity = 0;
}

static struct bucket **
table_get_bucket(struct table *table, void *key)
{
    struct bucket **bucket = table->buckets + (table->hash(key) % (unsigned long)table->capacity);
    while (*bucket) {
        if (table->cmp((*bucket)->key, key)) {
            break;
        }
        bucket = &(*bucket)->next;
    }
    return bucket;
}

static void
table_rehash(struct table *table)
{
    struct bucket **old_buckets = table->buckets;
    int old_capacity = table->capacity;
    int new_capacity = 2 * old_capacity;

    struct bucket **new_buckets = calloc((size_t)new_capacity, sizeof(struct bucket *));
    if (!new_buckets) return;

    table->capacity = new_capacity;
    table->buckets = new_buckets;

    for (int i = 0; i < old_capacity; ++i) {
        struct bucket *bucket = old_buckets[i];
        while (bucket) {
            struct bucket *next = bucket->next;
            unsigned long idx = table->hash(bucket->key) % (unsigned long)new_capacity;
            bucket->next = new_buckets[idx];
            new_buckets[idx] = bucket;
            bucket = next;
        }
    }

    free(old_buckets);
}

void _table_add(struct table *table, void *key, int key_size, void *value)
{
    struct bucket **bucket = table_get_bucket(table, key);
    if (*bucket) {
        if (!(*bucket)->value) {
            (*bucket)->value = value;
        }
    } else {
        struct bucket *new_bucket = malloc(sizeof(struct bucket));
        void *new_key = malloc((size_t)key_size);
        if (!new_bucket || !new_key) {
            free(new_bucket);
            free(new_key);
            fprintf(stderr, "fatal error: out of memory allocating hash table entry\n");
            exit(EXIT_FAILURE);
        }

        new_bucket->key = new_key;
        new_bucket->value = value;
        memcpy(new_bucket->key, key, (size_t)key_size);
        new_bucket->next = NULL;
        *bucket = new_bucket;
        ++table->count;

        float load = (1.0f * table->count) / table->capacity;
        if (load > table->max_load) {
            table_rehash(table);
        }
    }
}

void table_remove(struct table *table, void *key)
{
    struct bucket *next, **bucket = table_get_bucket(table, key);
    if (*bucket) {
        free((*bucket)->key);
        next = (*bucket)->next;
        free(*bucket);
        *bucket = next;
        --table->count;
    }
}

void *table_find(struct table *table, void *key)
{
    struct bucket *bucket = *table_get_bucket(table, key);
    return bucket ? bucket->value : NULL;
}
#endif
