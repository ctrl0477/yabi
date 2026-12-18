#include "../../src/manifest.m"

#define TEST_SIG(name) bool test_##name(void)
typedef TEST_SIG(function);

#define TEST_FUNC(name, ...) static TEST_SIG(name) { const char *test_name = #name; bool result = true; { __VA_ARGS__ } return result; }
#define TEST_CHECK(r, e) do { \
    __typeof__(r) _r = (r); \
    __typeof__(e) _e = (e); \
    if (_r != _e) { \
        printf("                   \e[1;33m%s\e[m\e[1;31m#%d %s != %s\e[m \e[1;31m(%lld != %lld)\e[m\n", \
               test_name, __LINE__, #r, #e, (long long)_r, (long long)_e); \
        result = false; \
    } \
} while (0)

#include "area.c"
#include "core.c"

#define TEST_ENTRY(name) { #name, test_##name },
#define TEST_LIST                                              \
    TEST_ENTRY(display_area_is_in_direction)                   \
    TEST_ENTRY(closest_display_in_direction)                   \
    TEST_ENTRY(ts_string_escape_cases)                         \
    TEST_ENTRY(ts_buf_interleaved_growth)                      \
    TEST_ENTRY(hashtable_operations)                           \
    TEST_ENTRY(token_integer_and_hex_parsing)                  \
    TEST_ENTRY(fixed1616_conversion)                           \
    TEST_ENTRY(view_node_stack_and_bfs_bounds)                 \
    TEST_ENTRY(view_swap_node_window_cases)                    \
    TEST_ENTRY(window_tab_member_release)                      \
    TEST_ENTRY(default_config_file_creation)                   \
    TEST_ENTRY(skip_window_focus_animation_guards)             \
    TEST_ENTRY(scratchpad_auto_hide_and_rule_effects)

static struct {
    const char *name;
    test_function *func;
} tests[] = {
    TEST_LIST
};

int main(void)
{
    if (!ts_init(MEGABYTES(1))) {
        fprintf(stderr, "failed to initialise temporary storage for tests\n");
        return EXIT_FAILURE;
    }

    int succeeded = 0;
    int failed = 0;
    int total = array_count(tests);
    printf("\e[1;34m -- Running %d tests\e[m\n\n", total);

    uint64_t begin_time = read_os_timer();

    for (int i = 0; i < total; ++i) {
        ts_reset();
        uint64_t start_time = read_os_timer();
        bool result = tests[i].func();
        double ms_elapsed = elapsed_ms_since(start_time, read_os_timer());

        printf("(%0.4fms) %s \e[1;33m%s\e[m\n", ms_elapsed, result ? "\e[1;32msuccess\e[m" : " \e[1;31mfailed\e[m", tests[i].name);
        if (result) ++succeeded; else ++failed;
    }

    double ms_elapsed = elapsed_ms_since(begin_time, read_os_timer());
    printf("\n\e[1;34m -- Completed (%0.4fms)\e[m\n", ms_elapsed);
    printf("\t%d \e[1;32msucceeded\e[m\n", succeeded);
    printf("\t%d \e[1;31mfailed\e[m\n", failed);
    printf("\t%d \e[1;33mtotal\e[m\n", total);

    return total == succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}
