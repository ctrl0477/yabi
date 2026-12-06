static TABLE_HASH_FUNC(test_hash_int)
{
    return (unsigned long)(*(int *)key);
}

static TABLE_COMPARE_FUNC(test_cmp_int)
{
    return *(int *)key_a == *(int *)key_b;
}

TEST_FUNC(ts_string_escape_cases,
{
    TEST_CHECK(ts_string_escape(NULL) == NULL, true);
    TEST_CHECK(ts_string_escape("plain text 123") == NULL, true);

    char *esc_quote = ts_string_escape("a\"b\\c\nd\te");
    TEST_CHECK(esc_quote != NULL, true);
    TEST_CHECK(strcmp(esc_quote, "a\\\"b\\\\c\\nd\\te") == 0, true);

    char ctrl[] = { 'x', 0x01, 'y', '\0' };
    char *esc_ctrl = ts_string_escape(ctrl);
    TEST_CHECK(esc_ctrl != NULL, true);
    TEST_CHECK(strcmp(esc_ctrl, "x\\u0001y") == 0, true);
});

TEST_FUNC(ts_buf_interleaved_growth,
{
    int *buf = NULL;
    for (int i = 0; i < 4; ++i) {
        ts_buf_push(buf, i * 10);
    }

    // Interleave an unrelated allocation in temporary storage before growing buf.
    char *sentinel = ts_alloc_unaligned(32);
    memset(sentinel, 0x5A, 32);

    for (int i = 4; i < 64; ++i) {
        ts_buf_push(buf, i * 10);
    }

    // Verify sentinel was not overwritten by buf growth.
    for (int i = 0; i < 32; ++i) {
        TEST_CHECK((unsigned char)sentinel[i], 0x5A);
    }

    TEST_CHECK(ts_buf_len(buf), 64);
    for (int i = 0; i < 64; ++i) {
        TEST_CHECK(buf[i], i * 10);
    }
});

TEST_FUNC(hashtable_operations,
{
    struct table tbl;
    table_init(&tbl, 4, test_hash_int, test_cmp_int);

    int values[64];
    for (int i = 0; i < 64; ++i) {
        values[i] = i + 100;
        table_add(&tbl, &i, &values[i]);
    }

    TEST_CHECK(tbl.count, 64);
    for (int i = 0; i < 64; ++i) {
        int *found = table_find(&tbl, &i);
        TEST_CHECK(found != NULL, true);
        TEST_CHECK(*found, i + 100);
    }

    for (int i = 0; i < 64; i += 2) {
        table_remove(&tbl, &i);
    }
    TEST_CHECK(tbl.count, 32);

    for (int i = 0; i < 64; ++i) {
        int *found = table_find(&tbl, &i);
        TEST_CHECK(found != NULL, (i % 2) != 0);
    }

    table_free(&tbl);
    TEST_CHECK(tbl.count, 0);
    TEST_CHECK(tbl.capacity, 0);
    TEST_CHECK(tbl.buckets == NULL, true);
});

TEST_FUNC(token_integer_and_hex_parsing,
{
    int ival = 0;
    struct token t_ok = { "12345", 5 };
    TEST_CHECK(token_is_positive_integer(t_ok, &ival), true);
    TEST_CHECK(ival, 12345);

    struct token t_overflow = { "999999999999", 12 };
    TEST_CHECK(token_is_positive_integer(t_overflow, &ival), false);

    uint32_t uval = 0;
    struct token h_ok = { "0xdeadbeef", 10 };
    TEST_CHECK(token_is_hexadecimal(h_ok, &uval), true);
    TEST_CHECK(uval == 0xdeadbeefU, true);

    struct token h_overflow = { "0x100000000", 11 };
    TEST_CHECK(token_is_hexadecimal(h_overflow, &uval), false);
});

TEST_FUNC(fixed1616_conversion,
{
    TEST_CHECK(iss_double_to_fixed1616(0.0), 0);
    TEST_CHECK(iss_double_to_fixed1616(1.0), 65536);
    TEST_CHECK(iss_double_to_fixed1616(-1.5), -98304);
    TEST_CHECK(iss_double_to_fixed1616(NAN), 0);
    TEST_CHECK(iss_double_to_fixed1616(1e12), INT32_MAX);
    TEST_CHECK(iss_double_to_fixed1616(-1e12), INT32_MIN);
});

TEST_FUNC(view_node_stack_and_bfs_bounds,
{
    TEST_CHECK(view_find_min_depth_leaf_node(NULL) == NULL, true);

    struct window_node node = {0};
    for (uint32_t i = 1; i <= NODE_MAX_WINDOW_COUNT + 5; ++i) {
        struct window w = { .id = i };
        view_stack_window_node(&node, &w);
    }

    TEST_CHECK(node.window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(node.window_order[0], (uint32_t)NODE_MAX_WINDOW_COUNT);
});
