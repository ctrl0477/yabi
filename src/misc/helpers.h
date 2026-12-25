#ifndef HELPERS_H
#define HELPERS_H

static inline uint64_t read_os_timer(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static inline float elapsed_ms_since(uint64_t start_ns, uint64_t now_ns)
{
    return now_ns > start_ns ? (float)(now_ns - start_ns) * 1e-6f : 0.0f;
}

static const CFStringRef kAXEnhancedUserInterface = CFSTR("AXEnhancedUserInterface");

static const char *bool_str[] = { "off", "on" };

static const char *layer_str[] =
{
    [LAYER_BELOW]  = "below",
    [LAYER_NORMAL] = "normal",
    [LAYER_ABOVE]  = "above"
};

static inline bool socket_open(int *sockfd)
{
    *sockfd = socket(AF_UNIX, SOCK_STREAM, 0);
    return *sockfd != -1;
}

static inline bool socket_connect(int sockfd, char *socket_path)
{
    struct sockaddr_un socket_address = {0};
    socket_address.sun_family = AF_UNIX;

    int written = snprintf(socket_address.sun_path, sizeof(socket_address.sun_path), "%s", socket_path);
    if (written < 0 || (size_t)written >= sizeof(socket_address.sun_path)) return false;

    return connect(sockfd, (struct sockaddr *) &socket_address, sizeof(socket_address)) != -1;
}

static inline void socket_close(int sockfd)
{
    shutdown(sockfd, SHUT_RDWR);
    close(sockfd);
}

static inline char *json_optional_bool(int value)
{
    if (value == 0) return "null";
    if (value == 1) return "true";

    return "false";
}

static inline char *json_bool(bool value)
{
    return value ? "true" : "false";
}

static inline bool is_root(void)
{
    return getuid() == 0 || geteuid() == 0;
}

static inline bool string_equals(const char *a, const char *b)
{
    return a && b && strcmp(a, b) == 0;
}

static inline char *ts_string_escape(char *s)
{
    if (!s) return NULL;

    char *cursor = s;
    int num_replacements = 0;

    while (*cursor) {
        unsigned char c = (unsigned char)*cursor;
        if ((c == '"') ||
            (c == '\\') ||
            (c == '\b') ||
            (c == '\f') ||
            (c == '\n') ||
            (c == '\r') ||
            (c == '\t')) {
            ++num_replacements;
        } else if (c < 0x20) {
            num_replacements += 5;
        }

        ++cursor;
    }

    if (num_replacements == 0) return NULL;

    int size_in_bytes = (int)(cursor - s) + num_replacements;
    char *result = ts_alloc_unaligned(sizeof(char) * (size_in_bytes + 1));
    result[size_in_bytes] = '\0';

    for (char *dst = result, *src = s; *src; ++src) {
        unsigned char c = (unsigned char)*src;
        if (c == '"') {
            *dst++ = '\\';
            *dst++ = '"';
        } else if (c == '\\') {
            *dst++ = '\\';
            *dst++ = '\\';
        } else if (c == '\b') {
            *dst++ = '\\';
            *dst++ = 'b';
        } else if (c == '\f') {
            *dst++ = '\\';
            *dst++ = 'f';
        } else if (c == '\n') {
            *dst++ = '\\';
            *dst++ = 'n';
        } else if (c == '\r') {
            *dst++ = '\\';
            *dst++ = 'r';
        } else if (c == '\t') {
            *dst++ = '\\';
            *dst++ = 't';
        } else if (c < 0x20) {
            *dst++ = '\\';
            *dst++ = 'u';
            snprintf(dst, 5, "%04x", (unsigned int)c);
            dst += 4;
        } else {
            *dst++ = *src;
        }
    }

    return result;
}

static inline CFArrayRef cfarray_of_cfnumbers(void *values, size_t size, int count, CFNumberType type)
{
    if (count <= 0) return CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);

    CFNumberRef *temp = ts_alloc_list(CFNumberRef, (uint64_t)count);
    int created = 0;

    for (int i = 0; i < count; ++i) {
        CFNumberRef num = CFNumberCreate(NULL, type, ((char *)values) + (size * (size_t)i));
        if (num) temp[created++] = num;
    }

    CFArrayRef result = CFArrayCreate(NULL, (const void **)temp, created, &kCFTypeArrayCallBacks);

    for (int i = 0; i < created; ++i) {
        CFRelease(temp[i]);
    }

    return result;
}

static inline char *ts_cfstring_copy(CFStringRef string)
{
    if (!string) return NULL;
    CFIndex num_bytes = CFStringGetMaximumSizeForEncoding(CFStringGetLength(string), kCFStringEncodingUTF8);
    if (num_bytes == kCFNotFound) return NULL;
    char *result = ts_alloc_unaligned((uint64_t)num_bytes + 1);

    if (!CFStringGetCString(string, result, num_bytes + 1, kCFStringEncodingUTF8)) {
        result = NULL;
    }

    return result;
}

static inline char *cfstring_copy(CFStringRef string)
{
    if (!string) return NULL;
    CFIndex num_bytes = CFStringGetMaximumSizeForEncoding(CFStringGetLength(string), kCFStringEncodingUTF8);
    if (num_bytes == kCFNotFound) return NULL;
    char *result = malloc((size_t)num_bytes + 1);
    if (!result) return NULL;

    if (!CFStringGetCString(string, result, num_bytes + 1, kCFStringEncodingUTF8)) {
        free(result);
        result = NULL;
    }

    return result;
}

static inline char *ts_string_copy(char *s)
{
    int length = strlen(s);
    char *result = ts_alloc_unaligned(length + 1);

    memcpy(result, s, length);
    result[length] = '\0';
    return result;
}

static inline char *string_copy(char *s)
{
    int length = strlen(s);
    char *result = malloc(length + 1);
    if (!result) return NULL;

    memcpy(result, s, length);
    result[length] = '\0';
    return result;
}

static inline bool directory_exists(char *filename)
{
    struct stat buffer;

    if (stat(filename, &buffer) != 0) {
        return false;
    }

    return S_ISDIR(buffer.st_mode);
}

static inline bool file_exists(char *filename)
{
    struct stat buffer;

    if (stat(filename, &buffer) != 0) {
        return false;
    }

    if (S_ISDIR(buffer.st_mode)) {
        return false;
    }

    return true;
}

static inline bool file_can_execute(char *filename)
{
    return access(filename, X_OK) == 0;
}

static bool get_app_config_file(const char *app_name, const char *filename, char *buffer, int buffer_size)
{
    char *xdg_home = getenv("XDG_CONFIG_HOME");
    if (xdg_home && *xdg_home) {
        snprintf(buffer, (size_t)buffer_size, "%s/%s/%s", xdg_home, app_name, filename);
        if (file_exists(buffer)) return true;
    }

    char *home = getenv("HOME");
    if (!home || !*home) return false;

    snprintf(buffer, (size_t)buffer_size, "%s/.config/%s/%s", home, app_name, filename);
    if (file_exists(buffer)) return true;

    snprintf(buffer, (size_t)buffer_size, "%s/.%s", home, filename);
    return file_exists(buffer);
}

static bool get_config_file(char *restrict filename, char *restrict buffer, int buffer_size)
{
    return get_app_config_file("yabi", filename, buffer, buffer_size);
}

static bool get_skhd_config_file(char *restrict buffer, int buffer_size)
{
    return get_app_config_file("skhd", "skhdrc", buffer, buffer_size);
}

static const char DEFAULT_CONFIG_CONTENT[] =
    "#!/usr/bin/env sh\n"
    "\n"
    "# global settings\n"
    "yabi -m config                                  \\\n"
    "    window_native_tabs           on             \\\n"
    "    mouse_follows_focus          on             \\\n"
    "    focus_follows_mouse          autofocus      \\\n"
    "    display_arrangement_order    default        \\\n"
    "    window_origin_display        default        \\\n"
    "    window_placement             second_child   \\\n"
    "    window_insertion_point       focused        \\\n"
    "    split_ratio                  0.50           \\\n"
    "    top_padding                  3              \\\n"
    "    bottom_padding               3              \\\n"
    "    left_padding                 3              \\\n"
    "    right_padding                3              \\\n"
    "    window_gap                   3              \\\n"
    "    layout                       bsp            \\\n"
    "    mouse_modifier               fn             \\\n"
    "    mouse_action1                move           \\\n"
    "    mouse_action2                resize         \\\n"
    "    mouse_drop_action            swap\n"
    "\n"
    "# window rules\n"
    "yabi -m rule --add label=\"quake-terminal\" app=\"^Alacritty$\" title=\"^QuakeTerminal$\" scratchpad=quake auto_hide=on grid=6:6:1:1:4:4\n";

static const char DEFAULT_SKHD_CONFIG_CONTENT[] =
    "# Navigating windows within a space\n"
    "alt - h : yabi -m window --focus west\n"
    "alt - j : yabi -m window --focus south\n"
    "alt - k : yabi -m window --focus north\n"
    "alt - l : yabi -m window --focus east\n"
    "\n"
    "# Moving windows within a space\n"
    "shift + alt - h : yabi -m window --swap west\n"
    "shift + alt - j : yabi -m window --swap south\n"
    "shift + alt - k : yabi -m window --swap north\n"
    "shift + alt - l : yabi -m window --swap east\n"
    "\n"
    "# Change space\n"
    "alt - 1 : yabi -m space --focus 1\n"
    "alt - 2 : yabi -m space --focus 2\n"
    "alt - 3 : yabi -m space --focus 3\n"
    "alt - 4 : yabi -m space --focus 4\n"
    "alt - 5 : yabi -m space --focus 5\n"
    "alt - 6 : yabi -m space --focus 6\n"
    "alt - 7 : yabi -m space --focus 7\n"
    "alt - 8 : yabi -m space --focus 8\n"
    "alt - 9 : yabi -m space --focus 9\n"
    "alt - 0 : yabi -m space --focus 10\n"
    "\n"
    "# Send window to a space\n"
    "shift + alt - 1 : yabi -m window --space 1\n"
    "shift + alt - 2 : yabi -m window --space 2\n"
    "shift + alt - 3 : yabi -m window --space 3\n"
    "shift + alt - 4 : yabi -m window --space 4\n"
    "shift + alt - 5 : yabi -m window --space 5\n"
    "shift + alt - 6 : yabi -m window --space 6\n"
    "shift + alt - 7 : yabi -m window --space 7\n"
    "shift + alt - 8 : yabi -m window --space 8\n"
    "shift + alt - 9 : yabi -m window --space 9\n"
    "shift + alt - 0 : yabi -m window --space 10\n"
    "\n"
    "# Toggle window float\n"
    "alt - t : yabi -m window --toggle float; \\\n"
    "          yabi -m window --grid 4:4:1:1:2:2\n"
    "\n"
    "# Simulated fullscreen\n"
    "alt - f : yabi -m window --toggle zoom-fullscreen\n"
    "\n"
    "# Native fullscreen\n"
    "shift + alt - f : yabi -m window --toggle native-fullscreen\n"
    "\n"
    "# Toggle quake terminal\n"
    "ctrl + alt - t : yabi -m window --toggle quake || open -n -a Alacritty --args -o window.dynamic_title=false --title QuakeTerminal\n";

static bool write_default_file(const char *dotfile, const char *content, size_t total, mode_t mode, char *buffer, int buffer_size)
{
    char *home = getenv("HOME");
    if (!home || !*home) return false;

    int written = snprintf(buffer, (size_t)buffer_size, "%s/.%s", home, dotfile);
    if (written < 0 || written >= buffer_size) return false;

    int fd = open(buffer, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
    if (fd == -1) return false;

    size_t offset = 0;

    while (offset < total) {
        ssize_t n = write(fd, content + offset, total - offset);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            unlink(buffer);
            return false;
        }
        offset += (size_t)n;
    }

    if (close(fd) == -1) {
        unlink(buffer);
        return false;
    }

    return true;
}

static bool write_default_config_file(char *buffer, int buffer_size)
{
    return write_default_file("yabirc", DEFAULT_CONFIG_CONTENT, sizeof(DEFAULT_CONFIG_CONTENT) - 1, 0755, buffer, buffer_size);
}

static bool write_default_skhd_config_file(char *buffer, int buffer_size)
{
    return write_default_file("skhdrc", DEFAULT_SKHD_CONFIG_CONTENT, sizeof(DEFAULT_SKHD_CONFIG_CONTENT) - 1, 0644, buffer, buffer_size);
}

static bool ensure_default_skhd_config_file(char *buffer, int buffer_size)
{
    if (get_skhd_config_file(buffer, buffer_size)) return false;

    if (write_default_skhd_config_file(buffer, buffer_size)) {
        debug("yabi: wrote default skhd configuration file '%s'\n", buffer);
        return true;
    }

    warn("yabi: could not create default skhd configuration file..\n");
    return false;
}

static void exec_config_file(char *config_file, int config_file_size)
{
    char skhd_config_file[PATH_MAX] = {0};
    ensure_default_skhd_config_file(skhd_config_file, sizeof(skhd_config_file));

    if (config_file[0] == '\0' && !get_config_file("yabirc", config_file, config_file_size)) {
        if (write_default_config_file(config_file, config_file_size)) {
            debug("yabi: wrote default configuration file '%s'\n", config_file);
        } else {
            warn("yabi: could not locate or create config file..\n");
            return;
        }
    }

    if (!file_exists(config_file)) {
        warn("yabi: configuration file '%s' does not exist..\n", config_file);
        return;
    }

    extern char **environ;
    pid_t pid = 0;
    int err;

    if (file_can_execute(config_file)) {
        char *argv[] = { config_file, NULL };
        err = posix_spawn(&pid, config_file, NULL, NULL, argv, environ);
    } else {
        char *argv[] = { "/usr/bin/env", "sh", config_file, NULL };
        err = posix_spawn(&pid, "/usr/bin/env", NULL, NULL, argv, environ);
    }

    if (err != 0) {
        warn("yabi: failed to load config file '%s'\n", config_file);
    }
}

enum ax_access
{
    AX_ACCESS_NONE,
    AX_ACCESS_PARTIAL,
    AX_ACCESS_FULL
};

//
// macOS 27.3 split the old Accessibility permission. yabi now belongs under
// "System & App Protection Override", where the user can allow it to control
// all apps or only chosen ones. AXIsProcessTrusted() returns true in both
// cases, so full access has to be checked against kAXTrustedCheckTargetAllApplications.
//
static inline bool ax_access_is_per_app(void)
{
    if (__builtin_available(macOS 27.3, *)) return true;
    return false;
}

static inline enum ax_access ax_access_check(bool prompt)
{
    CFBooleanRef prompt_value = prompt ? kCFBooleanTrue : kCFBooleanFalse;

    if (__builtin_available(macOS 27.3, *)) {
        const void *keys[] = { kAXTrustedCheckOptionPrompt, kAXTrustedCheckOptionTargetBundleIdentifier };
        const void *values[] = { prompt_value, kAXTrustedCheckTargetAllApplications };
        CFDictionaryRef options = CFDictionaryCreate(NULL, keys, values, array_count(keys), &kCFCopyStringDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        bool full = AXIsProcessTrustedWithOptions(options);
        CFRelease(options);

        if (full) return AX_ACCESS_FULL;
        return AXIsProcessTrusted() ? AX_ACCESS_PARTIAL : AX_ACCESS_NONE;
    }

    const void *keys[] = { kAXTrustedCheckOptionPrompt };
    const void *values[] = { prompt_value };
    CFDictionaryRef options = CFDictionaryCreate(NULL, keys, values, array_count(keys), &kCFCopyStringDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    bool result = AXIsProcessTrustedWithOptions(options);
    CFRelease(options);
    return result ? AX_ACCESS_FULL : AX_ACCESS_NONE;
}

static inline char *ax_access_settings_path(void)
{
    return ax_access_is_per_app()
         ? "System Settings > Privacy & Security > System & App Protection Override"
         : "System Settings > Privacy & Security > Accessibility";
}

static inline uint32_t ax_window_id(AXUIElementRef ref)
{
    uint32_t wid = 0;
    _AXUIElementGetWindow(ref, &wid);
    return wid;
}

static inline pid_t ax_window_pid(AXUIElementRef ref)
{
    pid_t pid = 0;
    AXUIElementGetPid(ref, &pid);
    return pid;
}

static inline bool ax_enhanced_userinterface(AXUIElementRef ref)
{
    Boolean result = 0;
    CFTypeRef value = NULL;

    if (AXUIElementCopyAttributeValue(ref, kAXEnhancedUserInterface, &value) == kAXErrorSuccess && value) {
        if (CFGetTypeID(value) == CFBooleanGetTypeID()) {
            result = CFBooleanGetValue(value);
        }
        CFRelease(value);
    }

    return result;
}

#define AX_ENHANCED_UI_WORKAROUND(r, c) \
do { \
    AXUIElementRef _ax_ref = (r); \
    bool _ax_eui = ax_enhanced_userinterface(_ax_ref); \
    if (_ax_eui) AXUIElementSetAttributeValue(_ax_ref, kAXEnhancedUserInterface, kCFBooleanFalse); \
    c \
    if (_ax_eui) AXUIElementSetAttributeValue(_ax_ref, kAXEnhancedUserInterface, kCFBooleanTrue); \
} while (0)

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline bool psn_is_valid(ProcessSerialNumber psn)
{
    return psn.highLongOfPSN != 0 || psn.lowLongOfPSN != 0;
}

static inline bool psn_equals(ProcessSerialNumber *a, ProcessSerialNumber *b)
{
    Boolean result;
    SameProcess(a, b, &result);
    return result == 1;
}
#pragma clang diagnostic pop

static inline bool cgrect_contains_point(CGRect r, CGPoint p)
{
    return p.x >= r.origin.x && p.x <= r.origin.x + r.size.width &&
           p.y >= r.origin.y && p.y <= r.origin.y + r.size.height;
}

static inline bool triangle_contains_point(CGPoint t[3], CGPoint p)
{
    CGFloat l1 = (p.x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (p.y - t[0].y);
    CGFloat l2 = (p.x - t[1].x) * (t[0].y - t[1].y) - (t[0].x - t[1].x) * (p.y - t[1].y);
    CGFloat l3 = (p.x - t[2].x) * (t[1].y - t[2].y) - (t[1].x - t[2].x) * (p.y - t[2].y);

    return (l1 > 0.0 && l2 > 0.0 && l3 > 0.0) || (l1 < 0.0 && l2 < 0.0 && l3 < 0.0);
}

static inline int regex_match(bool valid, regex_t *regex, const char *match)
{
    if (!valid) return REGEX_MATCH_UD;

    int result = regexec(regex, match, 0, NULL, 0);
    return result == 0 ? REGEX_MATCH_YES : REGEX_MATCH_NO;
}

static inline float clampf_range(float value, float min, float max)
{
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

#endif
