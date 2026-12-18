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

TEST_FUNC(view_swap_node_window_cases,
{
    struct window_node root = {0};
    struct window_node left = { .parent = &root };
    struct window_node right = { .parent = &root };
    root.left = &left;
    root.right = &right;

    left.window_list[0] = 10;
    left.window_order[0] = 10;
    left.window_count = 1;

    right.window_list[0] = 20;
    right.window_list[1] = 21;
    right.window_order[0] = 21;
    right.window_order[1] = 20;
    right.window_count = 2;

    struct view view = { .root = &root, .insertion_point = 10 };

    TEST_CHECK(view_swap_node_window(&view, 999, 100), false);
    TEST_CHECK(view.insertion_point, 10U);

    TEST_CHECK(view_swap_node_window(&view, 10, 11), true);
    TEST_CHECK(left.window_list[0], 11U);
    TEST_CHECK(left.window_order[0], 11U);
    TEST_CHECK(view.insertion_point, 11U);

    TEST_CHECK(view_swap_node_window(&view, 21, 22), true);
    TEST_CHECK(right.window_list[0], 20U);
    TEST_CHECK(right.window_list[1], 22U);
    TEST_CHECK(right.window_order[0], 22U);
    TEST_CHECK(right.window_order[1], 20U);
    TEST_CHECK(view.insertion_point, 11U);
});

TEST_FUNC(window_tab_member_release,
{
    struct window_manager wm = {0};
    table_init(&wm.window, 8, hash_wm, compare_wm);

    struct window w1 = { .id = 1, .flags = WINDOW_TAB_MEMBER | WINDOW_MOVABLE };
    struct window w2 = { .id = 2, .flags = WINDOW_FLOAT };
    struct window w3 = { .id = 3, .flags = WINDOW_TAB_MEMBER | WINDOW_FLOAT };

    table_add(&wm.window, &w1.id, &w1);
    table_add(&wm.window, &w2.id, &w2);
    table_add(&wm.window, &w3.id, &w3);

    window_manager_release_tab_members(&wm);

    TEST_CHECK(window_check_flag(&w1, WINDOW_TAB_MEMBER), false);
    TEST_CHECK(window_check_flag(&w1, WINDOW_MOVABLE), true);
    TEST_CHECK(window_check_flag(&w2, WINDOW_FLOAT), true);
    TEST_CHECK(window_check_flag(&w3, WINDOW_TAB_MEMBER), false);
    TEST_CHECK(window_check_flag(&w3, WINDOW_FLOAT), true);

    table_free(&wm.window);
});

TEST_FUNC(default_config_file_creation,
{
    char tmp_dir[] = "/tmp/yabi-test-home.XXXXXX";
    TEST_CHECK(mkdtemp(tmp_dir) != NULL, true);

    const char *orig_home = getenv("HOME");
    const char *orig_xdg  = getenv("XDG_CONFIG_HOME");
    char saved_home[PATH_MAX] = {0};
    char saved_xdg[PATH_MAX]  = {0};
    if (orig_home) snprintf(saved_home, sizeof(saved_home), "%s", orig_home);
    if (orig_xdg)  snprintf(saved_xdg, sizeof(saved_xdg), "%s", orig_xdg);

    setenv("HOME", tmp_dir, 1);
    unsetenv("XDG_CONFIG_HOME");

    char path[PATH_MAX] = {0};
    TEST_CHECK(get_config_file("yabirc", path, sizeof(path)), false);

    TEST_CHECK(write_default_config_file(path, sizeof(path)), true);
    TEST_CHECK(file_exists(path), true);
    TEST_CHECK(file_can_execute(path), true);
    TEST_CHECK(get_config_file("yabirc", path, sizeof(path)), true);

    // Must not overwrite an existing config file.
    TEST_CHECK(write_default_config_file(path, sizeof(path)), false);

    FILE *f = fopen(path, "r");
    TEST_CHECK(f != NULL, true);
    if (f) {
        char buf[4096] = {0};
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        TEST_CHECK(n, sizeof(DEFAULT_CONFIG_CONTENT) - 1);
        TEST_CHECK(strcmp(buf, DEFAULT_CONFIG_CONTENT) == 0, true);
    }

    // Default skhdrc is created when none exists in any allowed location.
    char skhd_path[PATH_MAX] = {0};
    TEST_CHECK(get_skhd_config_file(skhd_path, sizeof(skhd_path)), false);
    TEST_CHECK(ensure_default_skhd_config_file(skhd_path, sizeof(skhd_path)), true);
    TEST_CHECK(file_exists(skhd_path), true);
    TEST_CHECK(get_skhd_config_file(skhd_path, sizeof(skhd_path)), true);
    TEST_CHECK(ensure_default_skhd_config_file(skhd_path, sizeof(skhd_path)), false);

    FILE *sf = fopen(skhd_path, "r");
    TEST_CHECK(sf != NULL, true);
    if (sf) {
        char sbuf[4096] = {0};
        size_t sn = fread(sbuf, 1, sizeof(sbuf) - 1, sf);
        fclose(sf);
        TEST_CHECK(sn, sizeof(DEFAULT_SKHD_CONFIG_CONTENT) - 1);
        TEST_CHECK(strcmp(sbuf, DEFAULT_SKHD_CONFIG_CONTENT) == 0, true);
    }

    unlink(skhd_path);

    // Existing skhdrc in ~/.config/skhd/skhdrc prevents creating ~/.skhdrc.
    char dot_config[PATH_MAX] = {0};
    char dot_config_skhd[PATH_MAX] = {0};
    char xdg_skhd_file[PATH_MAX] = {0};
    snprintf(dot_config, sizeof(dot_config), "%s/.config", tmp_dir);
    snprintf(dot_config_skhd, sizeof(dot_config_skhd), "%s/skhd", dot_config);
    snprintf(xdg_skhd_file, sizeof(xdg_skhd_file), "%s/skhdrc", dot_config_skhd);
    TEST_CHECK(mkdir(dot_config, 0755), 0);
    TEST_CHECK(mkdir(dot_config_skhd, 0755), 0);
    FILE *ef = fopen(xdg_skhd_file, "w");
    TEST_CHECK(ef != NULL, true);
    if (ef) fclose(ef);

    TEST_CHECK(get_skhd_config_file(skhd_path, sizeof(skhd_path)), true);
    TEST_CHECK(strcmp(skhd_path, xdg_skhd_file) == 0, true);
    TEST_CHECK(ensure_default_skhd_config_file(skhd_path, sizeof(skhd_path)), false);

    char home_skhdrc[PATH_MAX] = {0};
    snprintf(home_skhdrc, sizeof(home_skhdrc), "%s/.skhdrc", tmp_dir);
    TEST_CHECK(file_exists(home_skhdrc), false);

    unlink(xdg_skhd_file);
    rmdir(dot_config_skhd);

    // Existing skhdrc in $XDG_CONFIG_HOME/skhd/skhdrc also prevents creating ~/.skhdrc.
    char custom_xdg[PATH_MAX] = {0};
    char custom_xdg_skhd[PATH_MAX] = {0};
    char custom_xdg_skhd_file[PATH_MAX] = {0};
    snprintf(custom_xdg, sizeof(custom_xdg), "%s/xdg", tmp_dir);
    snprintf(custom_xdg_skhd, sizeof(custom_xdg_skhd), "%s/skhd", custom_xdg);
    snprintf(custom_xdg_skhd_file, sizeof(custom_xdg_skhd_file), "%s/skhdrc", custom_xdg_skhd);
    TEST_CHECK(mkdir(custom_xdg, 0755), 0);
    TEST_CHECK(mkdir(custom_xdg_skhd, 0755), 0);
    FILE *xf = fopen(custom_xdg_skhd_file, "w");
    TEST_CHECK(xf != NULL, true);
    if (xf) fclose(xf);

    setenv("XDG_CONFIG_HOME", custom_xdg, 1);
    TEST_CHECK(get_skhd_config_file(skhd_path, sizeof(skhd_path)), true);
    TEST_CHECK(strcmp(skhd_path, custom_xdg_skhd_file) == 0, true);
    TEST_CHECK(ensure_default_skhd_config_file(skhd_path, sizeof(skhd_path)), false);
    TEST_CHECK(file_exists(home_skhdrc), false);

    unlink(custom_xdg_skhd_file);
    rmdir(custom_xdg_skhd);
    rmdir(custom_xdg);
    rmdir(dot_config);
    unlink(path);
    rmdir(tmp_dir);

    if (orig_home) setenv("HOME", saved_home, 1); else unsetenv("HOME");
    if (orig_xdg)  setenv("XDG_CONFIG_HOME", saved_xdg, 1); else unsetenv("XDG_CONFIG_HOME");
});

TEST_FUNC(skip_window_focus_animation_guards,
{
    uint64_t t0 = 10000000000ULL;
    uint64_t ms = 1000000ULL;

    ProcessSerialNumber zero_psn = { 0, 0 };
    ProcessSerialNumber valid_psn = { 0, 42 };
    TEST_CHECK(psn_is_valid(zero_psn), false);
    TEST_CHECK(psn_is_valid(valid_psn), true);

    // Disabled config never redirects.
    TEST_CHECK(should_skip_window_focus_animation(false, false, t0, 0, 0, 0, false, true, false), false);

    // In-flight synthesised gesture suppresses redirects.
    TEST_CHECK(should_skip_window_focus_animation(true, true, t0, 0, 0, 0, false, true, false), false);

    // Side-effect focus right after a space switch is suppressed.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, t0, 0, 0, false, false, false), false);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 349 * ms, t0, 0, 0, false, true, false), false);

    // Side-effect focus right after a window is closed/destroyed is suppressed.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, 0, t0, 0, false, false, false), false);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 349 * ms, 0, t0, 0, false, true, false), false);

    // Focus fallback while the previously focused window is already gone/ordered out is suppressed.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 5000 * ms, 0, 0, 0, false, true, true), false);

    // Once suppression windows elapse, normal non-Finder app switches redirect as expected.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 400 * ms, t0, 0, 0, false, false, false), true);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 400 * ms, 0, t0, 0, false, false, false), true);

    // Finder activating on an empty desktop does not jump to a Finder window on another space.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 5000 * ms, t0, 0, 0, true, false, false), false);

    // Finder activating while the active space has windows still redirects.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 5000 * ms, t0, 0, 0, true, true, false), true);

    // Explicit Cmd+Tab after a space switch or window destroy overrides suppression.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, t0, 0, t0 + 50 * ms, false, false, false), true);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, t0, 0, t0 + 50 * ms, true, false, false), true);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, 0, t0, t0 + 50 * ms, false, false, true), true);

    // A stale Cmd+Tab from before the space switch or window destroy does not bypass suppression.
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, t0, 0, t0 - 50 * ms, false, false, false), false);
    TEST_CHECK(should_skip_window_focus_animation(true, false, t0 + 100 * ms, 0, t0, t0 - 50 * ms, false, false, false), false);
});

TEST_FUNC(scratchpad_auto_hide_and_rule_effects,
{
    uint64_t t0 = 10000000000ULL;
    uint64_t ms = 1000000ULL;

    struct application app = { .pid = 4242, .is_hidden = false };
    struct window w = {
        .id = 101,
        .application = &app,
        .scratchpad = "quake",
        .rule_flags = WINDOW_RULE_AUTO_HIDE,
    };

    // Hides when another application becomes active.
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 9999, 0, 0, false), true);

    // Does not hide when the scratchpad's own application becomes active.
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 4242, 0, 0, false), false);

    // Suppresses auto-hide during the short show grace window, then resumes after it elapses.
    TEST_CHECK(should_auto_hide_scratchpad(&w, 101, t0, t0 + 100 * ms, 9999, 0, 0, false), false);
    TEST_CHECK(should_auto_hide_scratchpad(&w, 101, t0, t0 + 300 * ms, 9999, 0, 0, false), true);

    // Space checks hide only when the active space differs from the scratchpad's space.
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 0, 2, 1, true), true);
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 0, 1, 1, true), false);

    // Already hidden or non-auto-hide windows never trigger auto-hide.
    app.is_hidden = true;
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 9999, 0, 0, false), false);
    app.is_hidden = false;
    w.rule_flags = 0;
    TEST_CHECK(should_auto_hide_scratchpad(&w, 0, 0, t0, 9999, 0, 0, false), false);

    // Rule effect merging preserves scratchpad and auto_hide overrides.
    struct rule_effects a = { .scratchpad = "quake", .auto_hide = RULE_PROP_ON };
    struct rule_effects b = { .auto_hide = RULE_PROP_OFF };
    struct rule_effects combined = {0};
    rule_combine_effects(&a, &combined);
    TEST_CHECK(string_equals(combined.scratchpad, "quake"), true);
    TEST_CHECK(combined.auto_hide, RULE_PROP_ON);
    rule_combine_effects(&b, &combined);
    TEST_CHECK(string_equals(combined.scratchpad, "quake"), true);
    TEST_CHECK(combined.auto_hide, RULE_PROP_OFF);
});
