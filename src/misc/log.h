#ifndef LOG_H
#define LOG_H

extern bool g_verbose;

static inline __attribute__((format(printf, 1, 2))) void
debug(const char *format, ...)
{
    if (!g_verbose) return;

    va_list args;
    va_start(args, format);
    vfprintf(stdout, format, args);
    va_end(args);
}

static inline __attribute__((format(printf, 1, 2))) void
warn(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static inline _Noreturn __attribute__((format(printf, 1, 2))) void
error(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);

    exit(EXIT_FAILURE);
}

static inline _Noreturn __attribute__((format(printf, 1, 2))) void
require(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);

    // Exit with EXIT_SUCCESS so launchd KeepAlive does not respawn in a tight loop.
    exit(EXIT_SUCCESS);
}

static inline void
debug_message(const char *prefix, char *message)
{
    if (!g_verbose) return;

    fprintf(stdout, "%s:", prefix);

    for (; *message;) {
        fprintf(stdout, " %s", message);
        message += strlen(message) + 1;
    }

    putc('\n', stdout);
    fflush(stdout);
}

#endif
