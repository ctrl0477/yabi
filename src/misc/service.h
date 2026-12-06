#ifndef SERVICE_H
#define SERVICE_H

#define _PATH_LAUNCHCTL   "/bin/launchctl"
#define _NAME_YABI_PLIST "com.ctrl0477.yabi"
#define _PATH_YABI_PLIST "%s/Library/LaunchAgents/"_NAME_YABI_PLIST".plist"

#define _YABI_PLIST \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" \
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n" \
    "<plist version=\"1.0\">\n" \
    "<dict>\n" \
    "    <key>Label</key>\n" \
    "    <string>"_NAME_YABI_PLIST"</string>\n" \
    "    <key>ProgramArguments</key>\n" \
    "    <array>\n" \
    "        <string>%s</string>\n" \
    "    </array>\n" \
    "    <key>EnvironmentVariables</key>\n" \
    "    <dict>\n" \
    "        <key>PATH</key>\n" \
    "        <string>%s</string>\n" \
    "    </dict>\n" \
    "    <key>RunAtLoad</key>\n" \
    "    <true/>\n" \
    "    <key>KeepAlive</key>\n" \
    "    <dict>\n" \
    "        <key>SuccessfulExit</key>\n" \
    "        <false/>\n" \
    "        <key>Crashed</key>\n" \
    "        <true/>\n" \
    "    </dict>\n" \
    "    <key>StandardOutPath</key>\n" \
    "    <string>/tmp/yabi_%s.out.log</string>\n" \
    "    <key>StandardErrorPath</key>\n" \
    "    <string>/tmp/yabi_%s.err.log</string>\n" \
    "    <key>ProcessType</key>\n" \
    "    <string>Interactive</string>\n" \
    "    <key>Nice</key>\n" \
    "    <integer>-20</integer>\n" \
    "</dict>\n" \
    "</plist>"

//
// NOTE(asmvik): A launchd service has the following states:
//
//          1. Installed / Uninstalled
//          2. Active (Enable / Disable)
//          3. Bootstrapped (Load / Unload)
//          4. Running (Start / Stop)
//

static int safe_exec(char *const argv[], bool suppress_output)
{
    pid_t pid;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);

    if (suppress_output) {
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY | O_APPEND, 0);
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY | O_APPEND, 0);
    }

    int status = posix_spawn(&pid, argv[0], &actions, NULL, argv, NULL);
    posix_spawn_file_actions_destroy(&actions);
    if (status != 0) return 1;

    pid_t waited;
    while ((waited = waitpid(pid, &status, 0)) == -1 && errno == EINTR) {
        usleep(1000);
    }
    if (waited == -1) return 1;

    if (WIFSIGNALED(status) || WIFSTOPPED(status)) {
        return 1;
    }

    return WEXITSTATUS(status);
}

static char *xml_escape_alloc(const char *s)
{
    size_t len = 0;
    for (const char *p = s; *p; ++p) {
        if (*p == '&')      len += 5;
        else if (*p == '<') len += 4;
        else if (*p == '>') len += 4;
        else                len += 1;
    }

    char *out = malloc(len + 1);
    if (!out) {
        error("yabi: could not allocate memory for xml-escaped string! abort..\n");
    }

    char *dst = out;
    for (const char *p = s; *p; ++p) {
        if (*p == '&')      { memcpy(dst, "&amp;", 5); dst += 5; }
        else if (*p == '<') { memcpy(dst, "&lt;",  4); dst += 4; }
        else if (*p == '>') { memcpy(dst, "&gt;",  4); dst += 4; }
        else                { *dst++ = *p; }
    }
    *dst = '\0';
    return out;
}

static char *populate_plist_path(void)
{
    CFStringRef home_ref = (__bridge CFStringRef) NSHomeDirectoryForUser(NULL);
    char *home = home_ref ? cfstring_copy(home_ref) : NULL;

    if (!home) {
        error("yabi: unable to retrieve home directory! abort..\n");
    }

    int needed = snprintf(NULL, 0, _PATH_YABI_PLIST, home);
    if (needed < 0) {
        free(home);
        error("yabi: could not format plist path! abort..\n");
    }

    size_t size = (size_t)needed + 1;
    char *result = malloc(size);
    if (!result) {
        free(home);
        error("yabi: could not allocate memory for plist path! abort..\n");
    }

    snprintf(result, size, _PATH_YABI_PLIST, home);
    free(home);

    return result;
}

static char *populate_plist(int *length)
{
    char *user = getenv("USER");
    if (!user) {
        error("yabi: 'env USER' not set! abort..\n");
    }

    char *path_env = getenv("PATH");
    if (!path_env) {
        error("yabi: 'env PATH' not set! abort..\n");
    }

    char exe_path[PATH_MAX];
    unsigned int exe_path_size = sizeof(exe_path);
    if (_NSGetExecutablePath(exe_path, &exe_path_size) < 0) {
        error("yabi: unable to retrieve path of executable! abort..\n");
    }

    char *esc_exe  = xml_escape_alloc(exe_path);
    char *esc_path = xml_escape_alloc(path_env);
    char *esc_user = xml_escape_alloc(user);

    int needed = snprintf(NULL, 0, _YABI_PLIST, esc_exe, esc_path, esc_user, esc_user);
    if (needed < 0) {
        free(esc_exe);
        free(esc_path);
        free(esc_user);
        error("yabi: could not format plist contents! abort..\n");
    }

    size_t size = (size_t)needed + 1;
    char *result = malloc(size);
    if (!result) {
        free(esc_exe);
        free(esc_path);
        free(esc_user);
        error("yabi: could not allocate memory for plist contents! abort..\n");
    }

    snprintf(result, size, _YABI_PLIST, esc_exe, esc_path, esc_user, esc_user);
    *length = needed;

    free(esc_exe);
    free(esc_path);
    free(esc_user);

    return result;
}

static inline void ensure_directory_exists(char *yabi_plist_path)
{
    char *last_slash = strrchr(yabi_plist_path, '/');
    if (!last_slash) return;

    *last_slash = '\0';

    if (!directory_exists(yabi_plist_path)) {
        mkdir(yabi_plist_path, 0755);
    }

    *last_slash = '/';
}

static void format_service_targets(char *service_target, size_t service_size, char *domain_target, size_t domain_size)
{
    uid_t uid = getuid();
    if (service_target) snprintf(service_target, service_size, "gui/%u/%s", (unsigned)uid, _NAME_YABI_PLIST);
    if (domain_target)  snprintf(domain_target, domain_size, "gui/%u", (unsigned)uid);
}

static bool service_is_bootstrapped(const char *service_target)
{
    const char *const print_args[] = { _PATH_LAUNCHCTL, "print", service_target, NULL };
    return safe_exec((char *const *)print_args, true) == 0;
}

static int service_install_internal(char *yabi_plist_path)
{
    int yabi_plist_length = 0;
    char *yabi_plist = populate_plist(&yabi_plist_length);
    ensure_directory_exists(yabi_plist_path);

    FILE *handle = fopen(yabi_plist_path, "w");
    if (!handle) {
        free(yabi_plist);
        return 1;
    }

    size_t bytes = fwrite(yabi_plist, (size_t)yabi_plist_length, 1, handle);
    int result = bytes == 1 ? 0 : 1;
    fclose(handle);
    free(yabi_plist);

    return result;
}

static int service_install(void)
{
    char *yabi_plist_path = populate_plist_path();

    if (file_exists(yabi_plist_path)) {
        error("yabi: service file '%s' is already installed! abort..\n", yabi_plist_path);
    }

    int result = service_install_internal(yabi_plist_path);
    free(yabi_plist_path);
    return result;
}

static int service_uninstall(void)
{
    char *yabi_plist_path = populate_plist_path();

    if (!file_exists(yabi_plist_path)) {
        error("yabi: service file '%s' is not installed! abort..\n", yabi_plist_path);
    }

    int result = unlink(yabi_plist_path) == 0 ? 0 : 1;
    free(yabi_plist_path);
    return result;
}

static int service_start(void)
{
    char *yabi_plist_path = populate_plist_path();
    if (!file_exists(yabi_plist_path)) {
        warn("yabi: service file '%s' is not installed! attempting installation..\n", yabi_plist_path);

        int install_result = service_install_internal(yabi_plist_path);
        if (install_result) {
            error("yabi: service file '%s' could not be installed! abort..\n", yabi_plist_path);
        }
    }

    char service_target[MAXLEN];
    char domain_target[MAXLEN];
    format_service_targets(service_target, sizeof(service_target), domain_target, sizeof(domain_target));

    int result;
    if (!service_is_bootstrapped(service_target)) {
        // Service is not bootstrapped and could be disabled; enable before bootstrapping.
        const char *const enable_args[] = { _PATH_LAUNCHCTL, "enable", service_target, NULL };
        safe_exec((char *const *)enable_args, false);

        const char *const bootstrap_args[] = { _PATH_LAUNCHCTL, "bootstrap", domain_target, yabi_plist_path, NULL };
        result = safe_exec((char *const *)bootstrap_args, false);
    } else {
        const char *const kickstart_args[] = { _PATH_LAUNCHCTL, "kickstart", service_target, NULL };
        result = safe_exec((char *const *)kickstart_args, false);
    }

    free(yabi_plist_path);
    return result;
}

static int service_restart(void)
{
    char *yabi_plist_path = populate_plist_path();
    if (!file_exists(yabi_plist_path)) {
        error("yabi: service file '%s' is not installed! abort..\n", yabi_plist_path);
    }

    char service_target[MAXLEN];
    format_service_targets(service_target, sizeof(service_target), NULL, 0);

    const char *const kickstart_args[] = { _PATH_LAUNCHCTL, "kickstart", "-k", service_target, NULL };
    int result = safe_exec((char *const *)kickstart_args, false);
    free(yabi_plist_path);
    return result;
}

static int service_stop(void)
{
    char *yabi_plist_path = populate_plist_path();
    if (!file_exists(yabi_plist_path)) {
        error("yabi: service file '%s' is not installed! abort..\n", yabi_plist_path);
    }

    char service_target[MAXLEN];
    char domain_target[MAXLEN];
    format_service_targets(service_target, sizeof(service_target), domain_target, sizeof(domain_target));

    int result;
    if (!service_is_bootstrapped(service_target)) {
        const char *const kill_args[] = { _PATH_LAUNCHCTL, "kill", "SIGTERM", service_target, NULL };
        result = safe_exec((char *const *)kill_args, false);
    } else {
        const char *const bootout_args[] = { _PATH_LAUNCHCTL, "bootout", domain_target, yabi_plist_path, NULL };
        safe_exec((char *const *)bootout_args, false);

        const char *const disable_args[] = { _PATH_LAUNCHCTL, "disable", service_target, NULL };
        result = safe_exec((char *const *)disable_args, false);
    }

    free(yabi_plist_path);
    return result;
}

#endif
