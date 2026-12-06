#ifndef APPLICATION_H
#define APPLICATION_H

#define OBSERVER_CALLBACK(name) void name(AXObserverRef observer, AXUIElementRef element, CFStringRef notification, void *context)
typedef OBSERVER_CALLBACK(observer_callback);

#define AX_APPLICATION_WINDOW_CREATED_INDEX       0
#define AX_APPLICATION_WINDOW_FOCUSED_INDEX       1
#define AX_APPLICATION_WINDOW_MOVED_INDEX         2
#define AX_APPLICATION_WINDOW_RESIZED_INDEX       3
#define AX_APPLICATION_WINDOW_TITLE_CHANGED_INDEX 4
#define AX_APPLICATION_WINDOW_MENU_OPENED_INDEX   5
#define AX_APPLICATION_WINDOW_MENU_CLOSED_INDEX   6
// NOTE: AXFocusedTabChanged is a private AppKit string with no SDK constant, and it stays out of
// AX_APPLICATION_ALL so an application that rejects it is not reported as unobserved.
#define AX_APPLICATION_WINDOW_FOCUSED_TAB_INDEX   7

#define AX_APPLICATION_WINDOW_CREATED       (1 << AX_APPLICATION_WINDOW_CREATED_INDEX)
#define AX_APPLICATION_WINDOW_FOCUSED       (1 << AX_APPLICATION_WINDOW_FOCUSED_INDEX)
#define AX_APPLICATION_WINDOW_MOVED         (1 << AX_APPLICATION_WINDOW_MOVED_INDEX)
#define AX_APPLICATION_WINDOW_RESIZED       (1 << AX_APPLICATION_WINDOW_RESIZED_INDEX)
#define AX_APPLICATION_WINDOW_TITLE_CHANGED (1 << AX_APPLICATION_WINDOW_TITLE_CHANGED_INDEX)
#define AX_APPLICATION_ALL                  (AX_APPLICATION_WINDOW_CREATED |\
                                             AX_APPLICATION_WINDOW_FOCUSED |\
                                             AX_APPLICATION_WINDOW_MOVED |\
                                             AX_APPLICATION_WINDOW_RESIZED |\
                                             AX_APPLICATION_WINDOW_TITLE_CHANGED)

static inline const char *ax_error_to_string(AXError err)
{
    switch (err) {
    case kAXErrorSuccess:                           return "kAXErrorSuccess";
    case kAXErrorFailure:                           return "kAXErrorFailure";
    case kAXErrorIllegalArgument:                   return "kAXErrorIllegalArgument";
    case kAXErrorInvalidUIElement:                  return "kAXErrorInvalidUIElement";
    case kAXErrorInvalidUIElementObserver:          return "kAXErrorInvalidUIElementObserver";
    case kAXErrorCannotComplete:                    return "kAXErrorCannotComplete";
    case kAXErrorAttributeUnsupported:              return "kAXErrorAttributeUnsupported";
    case kAXErrorActionUnsupported:                 return "kAXErrorActionUnsupported";
    case kAXErrorNotificationUnsupported:           return "kAXErrorNotificationUnsupported";
    case kAXErrorNotImplemented:                    return "kAXErrorNotImplemented";
    case kAXErrorNotificationAlreadyRegistered:     return "kAXErrorNotificationAlreadyRegistered";
    case kAXErrorNotificationNotRegistered:         return "kAXErrorNotificationNotRegistered";
    case kAXErrorAPIDisabled:                       return "kAXErrorAPIDisabled";
    case kAXErrorNoValue:                           return "kAXErrorNoValue";
    case kAXErrorParameterizedAttributeUnsupported: return "kAXErrorParameterizedAttributeUnsupported";
    case kAXErrorNotEnoughPrecision:                return "kAXErrorNotEnoughPrecision";
    default:                                        return "kAXErrorUnknown";
    }
}

static const char *ax_application_notification_str[] =
{
    [AX_APPLICATION_WINDOW_CREATED_INDEX]       = "kAXCreatedNotification",
    [AX_APPLICATION_WINDOW_FOCUSED_INDEX]       = "kAXFocusedWindowChangedNotification",
    [AX_APPLICATION_WINDOW_MOVED_INDEX]         = "kAXWindowMovedNotification",
    [AX_APPLICATION_WINDOW_RESIZED_INDEX]       = "kAXWindowResizedNotification",
    [AX_APPLICATION_WINDOW_TITLE_CHANGED_INDEX] = "kAXTitleChangedNotification",
    [AX_APPLICATION_WINDOW_MENU_OPENED_INDEX]   = "kAXMenuOpenedNotification",
    [AX_APPLICATION_WINDOW_MENU_CLOSED_INDEX]   = "kAXMenuClosedNotification",
    [AX_APPLICATION_WINDOW_FOCUSED_TAB_INDEX]   = "AXFocusedTabChanged"
};

static CFStringRef ax_application_notification[] =
{
    [AX_APPLICATION_WINDOW_CREATED_INDEX]       = kAXCreatedNotification,
    [AX_APPLICATION_WINDOW_FOCUSED_INDEX]       = kAXFocusedWindowChangedNotification,
    [AX_APPLICATION_WINDOW_MOVED_INDEX]         = kAXWindowMovedNotification,
    [AX_APPLICATION_WINDOW_RESIZED_INDEX]       = kAXWindowResizedNotification,
    [AX_APPLICATION_WINDOW_TITLE_CHANGED_INDEX] = kAXTitleChangedNotification,
    [AX_APPLICATION_WINDOW_MENU_OPENED_INDEX]   = kAXMenuOpenedNotification,
    [AX_APPLICATION_WINDOW_MENU_CLOSED_INDEX]   = kAXMenuClosedNotification,
    [AX_APPLICATION_WINDOW_FOCUSED_TAB_INDEX]   = CFSTR("AXFocusedTabChanged")
};

struct application
{
    AXUIElementRef ref;
    int connection;
    ProcessSerialNumber psn;
    pid_t pid;
    char *name;
    AXObserverRef observer_ref;
    uint8_t notification;
    bool is_observing;
    bool is_hidden;
    bool ax_retry;
};

bool application_is_frontmost(struct application *application);
bool application_is_hidden(struct application *application);
uint32_t application_main_window(struct application *application);
uint32_t application_focused_window(struct application *application);
CFArrayRef application_window_list(struct application *application);
bool application_observe(struct application *application);
void application_unobserve(struct application *application);
struct application *application_create(struct process *process);
void application_destroy(struct application *application);

#endif
