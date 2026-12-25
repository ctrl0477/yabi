#define SOCKET_PATH_FMT         "/tmp/yabi_%s.socket"
#define LCFILE_PATH_FMT         "/tmp/yabi_%s.lock"

#define SERVICE_INSTALL_OPT     "--install-service"
#define SERVICE_UNINSTALL_OPT   "--uninstall-service"
#define SERVICE_START_OPT       "--start-service"
#define SERVICE_RESTART_OPT     "--restart-service"
#define SERVICE_STOP_OPT        "--stop-service"
#define CLIENT_OPT_LONG         "--message"
#define CLIENT_OPT_SHRT         "-m"
#define CONFIG_OPT_LONG         "--config"
#define CONFIG_OPT_SHRT         "-c"
#define DEBUG_VERBOSE_OPT_LONG  "--verbose"
#define DEBUG_VERBOSE_OPT_SHRT  "-V"
#define VERSION_OPT_LONG        "--version"
#define VERSION_OPT_SHRT        "-v"
#define HELP_OPT_LONG           "--help"
#define HELP_OPT_SHRT           "-h"

#define MAJOR  10
#define MINOR  3
#define PATCH  1

struct signal *g_signal_event[SIGNAL_TYPE_COUNT];
struct process_manager g_process_manager;
struct display_manager g_display_manager;
struct window_manager g_window_manager;
struct space_manager g_space_manager;
struct memory_pool g_signal_storage;
struct mouse_state g_mouse_state;
struct event_loop g_event_loop;
void *g_workspace_context;

enum mission_control_mode g_mission_control_mode;
uint64_t g_mission_control_sid;
int g_layer_normal_window_level;
int g_layer_below_window_level;
int g_layer_above_window_level;
uint8_t g_event_bytes[0x100];

char g_socket_file[MAXLEN];
char g_config_file[PATH_MAX];
char g_lock_file[MAXLEN];

int g_connection;
bool g_verbose;
pid_t g_pid;

static int client_send_message(int argc, char **argv)
{
    if (argc <= 1) {
        error("yabi-msg: no arguments given! abort..\n");
    }

    char *user = getenv("USER");
    if (!user) {
        error("yabi-msg: 'env USER' not set! abort..\n");
    }

    int message_length = argc;
    int argl[argc];

    for (int i = 1; i < argc; ++i) {
        argl[i] = strlen(argv[i]);
        message_length += argl[i];
    }

    char *message = malloc(sizeof(int) + (size_t)message_length);
    if (!message) {
        error("yabi-msg: failed to allocate message buffer..\n");
    }
    char *temp = sizeof(int) + message;

    memcpy(message, &message_length, sizeof(int));
    for (int i = 1; i < argc; ++i) {
        memcpy(temp, argv[i], argl[i]);
        temp += argl[i];
        *temp++ = '\0';
    }
    *temp++ = '\0';

    int sockfd;
    char socket_file[MAXLEN];
    snprintf(socket_file, sizeof(socket_file), SOCKET_PATH_FMT, user);

    if (!socket_open(&sockfd)) {
        error("yabi-msg: failed to open socket..\n");
    }

    if (!socket_connect(sockfd, socket_file)) {
        error("yabi-msg: failed to connect to socket..\n");
    }

    size_t total_to_send = sizeof(int) + (size_t)message_length;
    size_t total_sent = 0;
    while (total_sent < total_to_send) {
        ssize_t sent = send(sockfd, message + total_sent, total_to_send - total_sent, 0);
        if (sent < 0) {
            if (errno == EINTR) continue;
            error("yabi-msg: failed to send data..\n");
        }
        total_sent += (size_t)sent;
    }

    shutdown(sockfd, SHUT_WR);
    free(message);

    int result = EXIT_SUCCESS;
    FILE *output = stdout;
    bool first_chunk = true;
    ssize_t bytes_read = 0;
    char rsp[BUFSIZ];

    for (;;) {
        bytes_read = read(sockfd, rsp, sizeof(rsp) - 1);
        if (bytes_read < 0) {
            if (errno == EINTR) continue;
            result = EXIT_FAILURE;
            break;
        }
        if (bytes_read == 0) break;

        rsp[bytes_read] = '\0';

        if (first_chunk && rsp[0] == FAILURE_MESSAGE[0]) {
            result = EXIT_FAILURE;
            output = stderr;
            fprintf(output, "%s", rsp + 1);
            fflush(output);
        } else {
            fprintf(output, "%s", rsp);
            fflush(output);
        }
        first_chunk = false;
    }

    socket_close(sockfd);
    return result;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline bool configure_settings_and_acquire_lock(void)
{
    char *user = getenv("USER");
    if (!user) {
        error("yabi: 'env USER' not set! abort..\n");
    }

    snprintf(g_socket_file, sizeof(g_socket_file), SOCKET_PATH_FMT, user);
    snprintf(g_lock_file, sizeof(g_lock_file), LCFILE_PATH_FMT, user);

    NSApplicationLoad();
    g_pid = getpid();
    memset(g_event_bytes, 0, sizeof(g_event_bytes));
    g_connection = SLSMainConnectionID();
    g_layer_normal_window_level = CGWindowLevelForKey(LAYER_NORMAL);
    g_layer_below_window_level  = CGWindowLevelForKey(LAYER_BELOW);
    g_layer_above_window_level  = CGWindowLevelForKey(LAYER_ABOVE);
    CGSGetConnectionPortById    = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "_CGSGetConnectionPortById");
    SLSPerformAsynchronousBridgedWindowManagementOperation = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "__ZL54SLSPerformAsynchronousBridgedWindowManagementOperationP47SLSAsynchronousBridgedWindowManagementOperation");

    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    CGSetLocalEventsSuppressionInterval(0.0f);
    CGEnableEventStateCombining(false);
    mouse_state_init(&g_mouse_state);

    int handle = open(g_lock_file, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (handle == -1) {
        error("yabi: could not create lock-file! abort..\n");
    }

    struct flock lockfd = {
        .l_start  = 0,
        .l_len    = 0,
        .l_pid    = g_pid,
        .l_type   = F_WRLCK,
        .l_whence = SEEK_SET
    };

    if (fcntl(handle, F_SETLK, &lockfd) == -1) {
        close(handle);
        return false;
    }
    return true;
}
#pragma clang diagnostic pop

static void parse_arguments(int argc, char **argv)
{
    if ((string_equals(argv[1], HELP_OPT_LONG)) ||
        (string_equals(argv[1], HELP_OPT_SHRT))) {
        fprintf(stdout, "Usage: yabi [option]\n"
                        "Options:\n"
                        "    --install-service      Write launchd service file to disk.\n"
                        "    --uninstall-service    Remove launchd service file from disk.\n"
                        "    --start-service        Enable, load, and start the launchd service.\n"
                        "    --restart-service      Attempts to restart the service instance.\n"
                        "    --stop-service         Stops a running instance of the service.\n"
                        "    --message, -m <msg>    Send message to a running instance of yabi.\n"
                        "    --config, -c <config>  Use the specified configuration file.\n"
                        "    --verbose, -V          Output debug information to stdout.\n"
                        "    --version, -v          Print version to stdout and exit.\n"
                        "    --help, -h             Print options to stdout and exit.\n"
                        "Type `man yabi` for more information, or visit: "
                        "https://github.com/ctrl0477/yabi/blob/v%d.%d.%d/doc/yabi.asciidoc\n", MAJOR, MINOR, PATCH);
        exit(EXIT_SUCCESS);
    }

    if ((string_equals(argv[1], VERSION_OPT_LONG)) ||
        (string_equals(argv[1], VERSION_OPT_SHRT))) {
        fprintf(stdout, "yabi-v%d.%d.%d\n", MAJOR, MINOR, PATCH);
        exit(EXIT_SUCCESS);
    }

    if ((string_equals(argv[1], CLIENT_OPT_LONG)) ||
        (string_equals(argv[1], CLIENT_OPT_SHRT))) {
        exit(client_send_message(argc-1, argv+1));
    }

    if (string_equals(argv[1], SERVICE_INSTALL_OPT)) {
        exit(service_install());
    }

    if (string_equals(argv[1], SERVICE_UNINSTALL_OPT)) {
        exit(service_uninstall());
    }

    if (string_equals(argv[1], SERVICE_START_OPT)) {
        exit(service_start());
    }

    if (string_equals(argv[1], SERVICE_RESTART_OPT)) {
        exit(service_restart());
    }

    if (string_equals(argv[1], SERVICE_STOP_OPT)) {
        exit(service_stop());
    }

    for (int i = 1; i < argc; ++i) {
        char *opt = argv[i];

        if ((string_equals(opt, DEBUG_VERBOSE_OPT_LONG)) ||
            (string_equals(opt, DEBUG_VERBOSE_OPT_SHRT))) {
            g_verbose = true;
        } else if ((string_equals(opt, CONFIG_OPT_LONG)) ||
                   (string_equals(opt, CONFIG_OPT_SHRT))) {
            char *val = i < argc - 1 ? argv[++i] : NULL;
            if (!val) error("yabi: option '%s|%s' requires an argument!\n", CONFIG_OPT_LONG, CONFIG_OPT_SHRT);
            snprintf(g_config_file, sizeof(g_config_file), "%s", val);
        } else {
            error("yabi: '%s' is not a valid option!\n", opt);
        }
    }
}

static void executable_path(char *buffer, size_t size)
{
    char raw[PATH_MAX];
    uint32_t raw_size = sizeof(raw);

    if (_NSGetExecutablePath(raw, &raw_size) != 0) {
        snprintf(buffer, size, "yabi");
        return;
    }

    char resolved[PATH_MAX];
    snprintf(buffer, size, "%s", realpath(raw, resolved) ? resolved : raw);
}

static void ax_access_report(enum ax_access access, char *path)
{
    char *settings = ax_access_settings_path();

    if (access == AX_ACCESS_PARTIAL) {
        warn("yabi: access is limited to some apps. yabi needs to control all apps.\n"
             "yabi: open %s, select yabi and allow it to control all apps instead of only chosen apps.\n",
             settings);
    } else if (ax_access_is_per_app()) {
        warn("yabi: no access to control other apps.\n"
             "yabi: open %s, turn on yabi and allow it to control all apps.\n"
             "yabi: if yabi is not listed, look under \"Recently Requested\", or click + and add: %s\n"
             "yabi: the \"Accessibility\" list is for assistive technologies; yabi does not belong there.\n",
             settings, path);
    } else {
        warn("yabi: no accessibility access.\n"
             "yabi: open %s and turn on yabi. If it is not listed, click + and add: %s\n",
             settings, path);
    }

    if (getppid() != 1) {
        warn("yabi: yabi was not started by launchd, so macOS checks the access of the app that started it (such as your terminal).\n"
             "yabi: run yabi as a service with 'yabi --start-service' so the permission belongs to yabi itself.\n");
    }

    warn("yabi: waiting for access. yabi starts by itself once full access is granted.\n");
}

//
// NOTE: yabi used to exit with status 0 when access was missing, so launchd
// never started it again. Now it waits, and once full access is granted it
// replaces itself with a fresh copy (same pid, so launchd keeps tracking it).
// Re-executing gives the new process a clean start with the granted access.
//
static void wait_for_accessibility_access(char **argv)
{
    enum ax_access access = ax_access_check(true);
    if (access == AX_ACCESS_FULL) return;

    char path[PATH_MAX];
    executable_path(path, sizeof(path));

    enum ax_access reported = access;
    ax_access_report(access, path);

    while ((access = ax_access_check(false)) != AX_ACCESS_FULL) {
        if (access != reported) {
            reported = access;
            ax_access_report(access, path);
        }
        sleep(2);
    }

    warn("yabi: full access granted. restarting yabi..\n");
    execv(path, argv);
    error("yabi: could not restart after access was granted (%s). abort..\n", strerror(errno));
}

#ifndef TESTS
int main(int argc, char **argv)
{
    if (argc > 1) {
        parse_arguments(argc, argv);
    }

    if (is_root()) {
        require("yabi: running as root is not allowed! abort..\n");
    }

    wait_for_accessibility_access(argv);

    if (!(SLSGetSpaceManagementMode(SLSMainConnectionID()) == 1)) {
        require("yabi: 'display has separate spaces' is disabled! abort..\n");
    }

    if (!ts_init(MEGABYTES(8))) {
        error("yabi: could not allocate temporary storage! abort..\n");
    }

    if (!memory_pool_init(&g_signal_storage, KILOBYTES(256))) {
        error("yabi: could not allocate event signal storage! abort..\n");
    }

    if (!configure_settings_and_acquire_lock()) {
        error("yabi: could not acquire lock-file! abort..\n");
    }

    if (!event_loop_begin(&g_event_loop)) {
        error("yabi: could not start event loop! abort..\n");
    }

    if (!workspace_event_handler_begin(&g_workspace_context)) {
        error("yabi: could not start workspace context! abort..\n");
    }

    if (!process_manager_begin(&g_process_manager)) {
        error("yabi: could not start process manager! abort..\n");
    }

    if (!display_manager_begin(&g_display_manager)) {
        error("yabi: could not start display manager! abort..\n");
    }

    window_manager_init(&g_window_manager);

    //
    // NOTE: A failed event tap is not fatal. Exiting here made launchd restart
    // yabi over and over. mouse_handler_begin logs the cause and keeps retrying,
    // so tiling and keyboard commands work while mouse actions are unavailable.
    //
    mouse_handler_begin(&g_mouse_state, g_window_manager.ffm_mode == FFM_DISABLED ? MOUSE_EVENT_MASK : MOUSE_EVENT_MASK_FFM);

    mission_control_observe();
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_SPACE_CREATED, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_SPACE_DESTROYED, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_CMD_TAB, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_WINDOW_DESTROYED, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_WINDOW_VISIBLE, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_ADDED_TO_SPACE, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, SLS_EVENT_REMOVED_FROM_SPACE, NULL);

    space_manager_begin(&g_space_manager);
    window_manager_begin(&g_space_manager, &g_window_manager);
    update_window_notifications();

    if (!message_loop_begin(g_socket_file)) {
        error("yabi: could not start message loop! abort..\n");
    }

    exec_config_file(g_config_file, sizeof(g_config_file));

    [NSApp run];

    return 0;
}
#endif

PROFILER_END_TRANSLATION_UNIT
