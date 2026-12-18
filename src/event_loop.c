extern struct event_loop g_event_loop;
extern struct process_manager g_process_manager;
extern struct display_manager g_display_manager;
extern struct space_manager g_space_manager;
extern struct window_manager g_window_manager;
extern struct mouse_state g_mouse_state;
extern enum mission_control_mode g_mission_control_mode;
extern uint64_t g_mission_control_sid;
extern int g_connection;
extern void *g_workspace_context;
volatile bool __pending_window_focus;
volatile bool __pending_gesture;
volatile bool __pending_synthesised_gesture;
volatile uint64_t __last_gesture_time;
volatile uint64_t __last_cmd_tab_time;
volatile uint64_t __last_space_switch_time;
volatile uint64_t __last_window_destroy_time;

#define SPACE_SWITCH_FOCUS_SUPPRESS_MS   350.0f
#define WINDOW_DESTROY_FOCUS_SUPPRESS_MS 350.0f

static inline bool should_skip_window_focus_animation(
    bool skip_enabled,
    bool pending_synthesised_gesture,
    uint64_t now,
    uint64_t last_space_switch_time,
    uint64_t last_window_destroy_time,
    uint64_t last_cmd_tab_time,
    bool is_finder,
    bool active_space_has_windows,
    bool focused_window_gone)
{
    if (!skip_enabled) return false;
    if (pending_synthesised_gesture) return false;

    uint64_t last_suppress_event = last_space_switch_time > last_window_destroy_time
                                       ? last_space_switch_time
                                       : last_window_destroy_time;
    bool recent_cmd_tab = last_cmd_tab_time > last_suppress_event &&
                          elapsed_ms_since(last_cmd_tab_time, now) < 1500.0f;

    if (!recent_cmd_tab) {
        if (last_space_switch_time &&
            elapsed_ms_since(last_space_switch_time, now) < SPACE_SWITCH_FOCUS_SUPPRESS_MS) {
            return false;
        }

        if (last_window_destroy_time &&
            elapsed_ms_since(last_window_destroy_time, now) < WINDOW_DESTROY_FOCUS_SUPPRESS_MS) {
            return false;
        }

        if (focused_window_gone) {
            return false;
        }

        if (is_finder && !active_space_has_windows) {
            return false;
        }
    }

    return true;
}

static bool event_loop_should_skip_window_focus_animation(ProcessSerialNumber *psn, uint64_t *out_now, uint64_t *out_last_cmd_tab_time)
{
    if (!g_space_manager.skip_window_focus_animation) return false;

    uint64_t now = read_os_timer();
    uint64_t last_cmd_tab_time = __atomic_load_n(&__last_cmd_tab_time, __ATOMIC_ACQUIRE);
    uint64_t last_space_switch_time = __atomic_load_n(&__last_space_switch_time, __ATOMIC_ACQUIRE);
    uint64_t last_window_destroy_time = __atomic_load_n(&__last_window_destroy_time, __ATOMIC_ACQUIRE);
    bool pending_gesture = __atomic_load_n(&__pending_synthesised_gesture, __ATOMIC_ACQUIRE);
    bool is_finder = psn_is_valid(g_process_manager.finder_psn) && psn_equals(psn, &g_process_manager.finder_psn);

    int active_window_count = 0;
    if (is_finder && g_space_manager.current_space_id) {
        space_window_list(g_space_manager.current_space_id, &active_window_count, false);
    }

    bool focused_window_gone = false;
    if (g_window_manager.focused_window_id) {
        struct window *focused = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (!focused || !window_is_valid(focused)) {
            focused_window_gone = true;
        } else {
            uint64_t focused_sid = window_space(focused->id);
            if (!focused_sid || focused_sid == g_space_manager.current_space_id) {
                uint8_t ordered_in = 1;
                SLSWindowIsOrderedIn(g_connection, focused->id, &ordered_in);
                if (!ordered_in) {
                    focused_window_gone = true;
                }
            }
        }
    }

    if (out_now) *out_now = now;
    if (out_last_cmd_tab_time) *out_last_cmd_tab_time = last_cmd_tab_time;

    return should_skip_window_focus_animation(true, pending_gesture, now, last_space_switch_time, last_window_destroy_time, last_cmd_tab_time, is_finder, active_window_count > 0, focused_window_gone);
}

static void update_window_notifications(void)
{
    int capacity = g_window_manager.window.count;
    if (capacity <= 0) return;

    int window_count = 0;
    uint32_t *window_list = ts_alloc_list(uint32_t, (uint64_t)capacity);

    // NOTE(asmvik): Subscribe to all windows because of window_destroyed notifications
    table_for (struct window *window, g_window_manager.window, {
        if (window_count < capacity) {
            window_list[window_count++] = window->id;
        }
    })

    SLSRequestNotificationsForWindows(g_connection, window_list, window_count);
}

static void window_refresh_ax_properties(struct window *window)
{
    if (window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    } else {
        window_clear_flag(window, WINDOW_MOVABLE);
    }

    if (window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    } else {
        window_clear_flag(window, WINDOW_RESIZABLE);
    }

    if (window->role) CFRelease(window->role);
    window->role = window_ax_role(window);

    if (window->subrole) CFRelease(window->subrole);
    window->subrole = window_ax_subrole(window);
}

static void window_did_receive_focus(struct window_manager *wm, struct mouse_state *ms, struct window *window)
{
    if (wm->focused_window_id != window->id) {
        if (ms->ffm_window_id != window->id && !window_check_flag(window, WINDOW_TAB_MEMBER)) {
            window_manager_centre_mouse(wm, window);
        }

        wm->last_window_id = wm->focused_window_id;
    }

    wm->focused_window_id = window->id;
    wm->focused_window_psn = window->application->psn;
    ms->ffm_window_id = 0;

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (!view) return;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || node->window_count <= 1) return;

    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_order[i] != window->id) continue;

        memmove(node->window_order + 1, node->window_order, sizeof(uint32_t) * i);
        node->window_order[0] = window->id;

        break;
    }
}

static void handle_active_space_changed(uint64_t sid)
{
    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(sid) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    struct view *view = space_manager_find_view(&g_space_manager, sid);

    if (space_manager_refresh_application_windows(&g_space_manager)) {
        struct window *focused_window = window_manager_focused_window(&g_window_manager);
        if (focused_window && window_manager_find_lost_focused_event(&g_window_manager, focused_window->id)) {
            window_did_receive_focus(&g_window_manager, &g_mouse_state, focused_window);
            window_manager_remove_lost_focused_event(&g_window_manager, focused_window->id);
        }
    }

    if (!mission_control_is_active() && space_is_user(sid)) {
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, sid);

        if (view_is_invalid(view)) {
            view_update(view);
        }

        if (view_is_dirty(view)) {
            window_node_flush(view->root);
            view_clear_flag(view, VIEW_IS_DIRTY);
        }
    }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static EVENT_HANDLER(APPLICATION_LAUNCHED)
{
    struct process *process = context;

    if (__atomic_load_n(&process->terminated, __ATOMIC_ACQUIRE)) {
        debug("%s: %s (%d) terminated during launch\n", __FUNCTION__, process->name, process->pid);
        window_manager_remove_lost_front_switched_event(&g_window_manager, process->pid);
        return;
    }

    if (!__atomic_load_n(&process->ns_application, __ATOMIC_ACQUIRE)) {
        debug("%s: %s (%d) missing ns_application. fetching..\n", __FUNCTION__, process->name, process->pid);
        __atomic_store_n(&process->ns_application, workspace_application_create_running_ns_application(process), __ATOMIC_RELEASE);

        if (!__atomic_load_n(&process->ns_application, __ATOMIC_ACQUIRE)) {
            debug("%s: %s (%d) unable to fetch ns_application..\n", __FUNCTION__, process->name, process->pid);

            __block ProcessSerialNumber psn = process->psn;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                struct process *_process = process_manager_find_process(&g_process_manager, &psn);
                if (_process) event_loop_post(&g_event_loop, APPLICATION_LAUNCHED, _process, 0);
            });

            return;
        }
    }

    if (!workspace_application_is_finished_launching(process)) {
        debug("%s: %s (%d) is not finished launching, subscribing to finishedLaunching changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_finished_launching(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

        if (workspace_application_is_finished_launching(process)) {
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_ACQUIRE);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"finishedLaunching" context:process];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

    if (!workspace_application_is_observable(process)) {
        debug("%s: %s (%d) is not observable, subscribing to activationPolicy changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_activation_policy(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

        if (workspace_application_is_observable(process)) {
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_ACQUIRE);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"activationPolicy" context:process];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

    //
    // NOTE(asmvik): If we somehow receive a duplicate launched event due to the subscription-timing-mess above,
    // simply ignore the event..
    //

    struct application *application = window_manager_find_application(&g_window_manager, process->pid);
    if (application) { return; } else { application = application_create(process); }

    if (!application_observe(application)) {
        bool ax_retry = application->ax_retry;

        application_unobserve(application);
        application_destroy(application);
        debug("%s: could not observe notifications for %s (%d) (%d)\n", __FUNCTION__, process->name, process->pid, ax_retry);

        if (ax_retry) {
            __block ProcessSerialNumber psn = process->psn;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                struct process *_process = process_manager_find_process(&g_process_manager, &psn);
                if (_process) event_loop_post(&g_event_loop, APPLICATION_LAUNCHED, _process, 0);
            });
        }

        return;
    }

    if (window_manager_find_lost_front_switched_event(&g_window_manager, process->pid)) {
        event_loop_post(&g_event_loop, APPLICATION_FRONT_SWITCHED, process, 0);
        window_manager_remove_lost_front_switched_event(&g_window_manager, process->pid);
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    window_manager_add_application(&g_window_manager, application);
    event_signal_push(SIGNAL_APPLICATION_LAUNCHED, application);

    int window_count;
    struct window **window_list = window_manager_add_application_windows(&g_space_manager, &g_window_manager, application, &window_count);
    uint32_t prev_window_id = g_window_manager.focused_window_id;

    uint64_t sid;
    bool default_origin = g_window_manager.window_origin_mode == WINDOW_ORIGIN_DEFAULT;

    if (!default_origin) {
        if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_FOCUSED) {
            sid = g_space_manager.current_space_id;
        } else /* if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_CURSOR) */ {
            sid = space_manager_cursor_space();
        }
    }

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (window_manager_should_manage_window(window) &&
            !window_check_flag(window, WINDOW_TAB_MEMBER) &&
            !window_manager_find_managed_window(&g_window_manager, window)) {
            if (default_origin) sid = window_space(window->id);

            struct view *view = space_manager_find_view(&g_space_manager, sid);
            if (view->layout != VIEW_FLOAT) {
                //
                // @cleanup
                //
                // :AXBatching
                //
                // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
                // making sure that each window is only moved and resized a single time, when the final layout has been computed.
                // This is necessary to make sure that we do not call the AX API for each modification to the tree.
                //

                view_add_window_node_with_insertion_point(view, window, prev_window_id);
                window_manager_add_managed_window(&g_window_manager, window, view);

                view_set_flag(view, VIEW_IS_DIRTY);
                view_list[view_count++] = view;

                prev_window_id = window->id;
            }
        }

        if (window_manager_is_window_eligible(window)) {
            event_signal_push(SIGNAL_WINDOW_CREATED, window);
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    update_window_notifications();
}

static EVENT_HANDLER(APPLICATION_TERMINATED)
{
    struct process *process = context;
    struct application *application = window_manager_find_application(&g_window_manager, process->pid);

    if (!application) {
        debug("%s: %s (%d) (not observed)\n", __FUNCTION__, process->name, process->pid);
        goto out;
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    event_signal_push(SIGNAL_APPLICATION_TERMINATED, application);
    window_manager_remove_application(&g_window_manager, application->pid);

    for (int i = 0; i < buf_len(g_window_manager.applications_to_refresh); ++i) {
        if (application == g_window_manager.applications_to_refresh[i]) {
            buf_del(g_window_manager.applications_to_refresh, i);
            break;
        }
    }

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);

    uint64_t active_sid = g_space_manager.current_space_id;
    bool was_front_app = application->pid == g_process_manager.front_pid;
    bool lost_focused_window = false;
    bool displaced_off_space = false;

    int affected_space_count = 0;
    uint64_t *affected_spaces = ts_alloc_list(uint64_t, window_count);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (!window_invalidate(window)) {
            window->application = NULL;
            continue;
        }

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        uint64_t sid = view ? view->sid : window_space(window->id);
        if (!sid && g_window_manager.focused_window_id == window->id) {
            sid = active_sid;
        }

        if (g_window_manager.focused_window_id == window->id) {
            lost_focused_window = true;
        } else if (g_window_manager.last_window_id == window->id && sid && sid == active_sid) {
            struct window *focused = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
            if (!focused || window_space(focused->id) != sid) {
                displaced_off_space = true;
            }
        }

        if (sid) {
            bool seen = false;
            for (int j = 0; j < affected_space_count; ++j) {
                if (affected_spaces[j] == sid) {
                    seen = true;
                    break;
                }
            }
            if (!seen) affected_spaces[affected_space_count++] = sid;
        }

        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }

        if (g_mouse_state.window == window) g_mouse_state.window = NULL;
        if (g_mouse_state.ffm_window_id == window->id) g_mouse_state.ffm_window_id = 0;
        if (g_window_manager.scratchpad_showing_wid == window->id) g_window_manager.scratchpad_showing_wid = 0;

        if (window->is_eligible) {
            event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
        }

        window_manager_remove_window(&g_window_manager, window->id);
        window_unobserve(window);
        window_destroy(window);
    }

    application_unobserve(application);
    application_destroy(application);

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    if (window_count > 0) {
        __atomic_store_n(&__last_window_destroy_time, read_os_timer(), __ATOMIC_RELEASE);
    }

    if (lost_focused_window) {
        g_window_manager.focused_window_id = 0;
    }

    for (int i = 0; i < affected_space_count; ++i) {
        uint64_t sid = affected_spaces[i];
        bool should_focus = space_is_visible(sid) && sid == active_sid &&
                            (lost_focused_window || displaced_off_space || was_front_app);
        window_manager_hand_off_space_focus(&g_window_manager, sid, 0, should_focus);
    }

    update_window_notifications();

out:
    process_destroy(process);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)
{
    struct process *process = context;
    if (g_window_manager.scratchpad_showing_wid) {
        struct window *showing = window_manager_find_window(&g_window_manager, g_window_manager.scratchpad_showing_wid);
        if (!showing || showing->application->pid == process->pid) {
            g_window_manager.scratchpad_showing_wid = 0;
        }
    }
    window_manager_auto_hide_scratchpads(&g_window_manager, process->pid, 0, false);

    struct application *application = window_manager_find_application(&g_window_manager, process->pid);

    if (!application) {
        window_manager_add_lost_front_switched_event(&g_window_manager, process->pid);
        return;
    }

    uint64_t now = 0;
    uint64_t last_cmd_tab_time = 0;
    if (event_loop_should_skip_window_focus_animation(&process->psn, &now, &last_cmd_tab_time)) {
        uint64_t psn_sid = process_manager_active_space_for_psn(application->connection);

        float dt = elapsed_ms_since(last_cmd_tab_time, now);
        if (dt > 1500.0f) {
            CFTypeRef dummy = NULL;
            AXUIElementCopyAttributeValue(application->ref, CFSTR("__fence"), &dummy);
            if (dummy) CFRelease(dummy);
        }

        if (__atomic_load_n(&__pending_window_focus, __ATOMIC_ACQUIRE) == false) {
            if (psn_sid && !space_is_visible(psn_sid)) {
                SLSSpaceSetFrontPSN(g_connection, psn_sid, process->psn);
                space_manager_focus_space_using_gesture(space_display_id(psn_sid), psn_sid);
            }
        }
    }

    struct application *deactivated_application = window_manager_find_application(&g_window_manager, g_process_manager.front_pid);
    if (deactivated_application) event_signal_push(SIGNAL_APPLICATION_DEACTIVATED, deactivated_application);

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    event_signal_push(SIGNAL_APPLICATION_ACTIVATED, application);
    g_process_manager.switch_event_time = GetCurrentEventTime();
    g_process_manager.last_front_pid = g_process_manager.front_pid;
    g_process_manager.front_pid = process->pid;
    event_signal_push(SIGNAL_APPLICATION_FRONT_SWITCHED, NULL);

    for (int i = 0; i < buf_len(g_window_manager.applications_to_refresh); ++i) {
        if (application == g_window_manager.applications_to_refresh[i]) {
            debug("%s: %s has windows that are not yet resolved\n", __FUNCTION__, application->name);
            window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager, application, i);
            break;
        }
    }

    uint32_t application_focused_window_id = application_focused_window(application);
    if (!application_focused_window_id) {
        g_window_manager.last_window_id = g_window_manager.focused_window_id;
        g_window_manager.focused_window_id = 0;
        g_window_manager.focused_window_psn = application->psn;
        g_mouse_state.ffm_window_id = 0;
        return;
    }

    struct window *window = window_manager_find_window(&g_window_manager, application_focused_window_id);
    if (!window) {
        window_manager_add_lost_focused_event(&g_window_manager, application_focused_window_id);
        return;
    }

    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
    __atomic_store_n(&__pending_window_focus, false, __ATOMIC_RELEASE);
}
#pragma clang diagnostic pop

static EVENT_HANDLER(APPLICATION_VISIBLE)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;

    debug("%s: %s\n", __FUNCTION__, application->name);
    application->is_hidden = false;

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);
    uint32_t prev_window_id = g_window_manager.last_window_id;

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (window_manager_should_manage_window(window) &&
            !window_check_flag(window, WINDOW_TAB_MEMBER) &&
            !window_manager_find_managed_window(&g_window_manager, window)) {
            struct view *view = space_manager_find_view(&g_space_manager, window_space(window->id));
            if (view->layout == VIEW_FLOAT) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_add_window_node_with_insertion_point(view, window, prev_window_id);
            window_manager_add_managed_window(&g_window_manager, window, view);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;

            prev_window_id = window->id;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    event_signal_push(SIGNAL_APPLICATION_VISIBLE, application);
}

static EVENT_HANDLER(APPLICATION_HIDDEN)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;

    debug("%s: %s\n", __FUNCTION__, application->name);
    application->is_hidden = true;

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    event_signal_push(SIGNAL_APPLICATION_HIDDEN, application);
}

static bool tabbed_window_swap(struct view *view, struct window *a, struct window *b);

#define TAB_SWITCH_PAIR_MS    250.0f
#define TAB_ORDERED_OUT_SLOTS 8

// NOTE: deduped by wid -- an open menu repeats the removal for its own untracked wid and would
// otherwise flush the entry the create reads back.
static struct {
    uint32_t wid[TAB_ORDERED_OUT_SLOTS];
    uint64_t time[TAB_ORDERED_OUT_SLOTS];
    int index;
} g_tab_ordered_out;

static void tab_ordered_out_record(uint32_t wid)
{
    for (int i = 0; i < TAB_ORDERED_OUT_SLOTS; ++i) {
        if (g_tab_ordered_out.wid[i] != wid) continue;
        g_tab_ordered_out.time[i] = read_os_timer();
        return;
    }

    g_tab_ordered_out.wid[g_tab_ordered_out.index] = wid;
    g_tab_ordered_out.time[g_tab_ordered_out.index] = read_os_timer();
    g_tab_ordered_out.index = (g_tab_ordered_out.index + 1) % TAB_ORDERED_OUT_SLOTS;
}

// NOTE: a recent removal alone cannot refuse the tile -- a new window of an app that posts the create
// before the space add is not ordered in either, and gets no 815 to recover on.
static bool tabbed_window_adopt_hidden(struct window *window)
{
    if (!g_window_manager.window_native_tabs) return false;

    uint64_t now = read_os_timer();

    for (int i = 0; i < TAB_ORDERED_OUT_SLOTS; ++i) {
        if (g_tab_ordered_out.wid[i] != window->id) continue;
        if (elapsed_ms_since(g_tab_ordered_out.time[i], now) >= TAB_SWITCH_PAIR_MS) return false;

        uint8_t ordered_in = 0;
        SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in);
        if (ordered_in) return false;

        window_set_flag(window, WINDOW_TAB_MEMBER);
        return true;
    }

    return false;
}

// NOTE: a floating group has no node to swap, so the state has to move to the tab that took over.
static void tabbed_window_hand_over_float(struct window *from, struct window *to)
{
    window_clear_flag(from, WINDOW_FLOAT);
    window_set_flag(from, WINDOW_TAB_MEMBER);
    window_set_flag(to, WINDOW_FLOAT);
    window_clear_flag(to, WINDOW_TAB_MEMBER);

    // NOTE: same as a swap -- the next tab pairs against the focused window.
    if (g_window_manager.focused_window_id == from->id) g_window_manager.focused_window_id = to->id;
}

static EVENT_HANDLER(WINDOW_CREATED)
{
    uint32_t window_id = ax_window_id(context);
    if (!window_id) { CFRelease(context); return; }

    struct window *existing_window = window_manager_find_window(&g_window_manager, window_id);
    if (existing_window) { CFRelease(context); return; }

    pid_t window_pid = ax_window_pid(context);
    if (!window_pid) { CFRelease(context); return; }

    struct application *application = window_manager_find_application(&g_window_manager, window_pid);
    if (!application) { CFRelease(context); return; }

    struct window *window = window_manager_create_and_add_window(&g_space_manager, &g_window_manager, application, context, window_id, true);
    if (!window) return;

    int rule_len = buf_len(g_window_manager.rules);
    for (int i = 0; i < rule_len; ++i) {
        if (rule_check_flag(&g_window_manager.rules[i], RULE_ONE_SHOT_REMOVE)) {
            rule_destroy(&g_window_manager.rules[i]);
            if (buf_del(g_window_manager.rules, i)) {
                --i;
                --rule_len;
            }
        }
    }

    if (window_manager_should_manage_window(window) &&
        !window_manager_find_managed_window(&g_window_manager, window) &&
        !tabbed_window_adopt_hidden(window)) {
        // NOTE: a new window whose same-app predecessor just left the space is that group's incoming
        // tab, and nothing else names the group -- the 1325/1326 pair cannot swap it because the
        // incoming window is not tracked until this event, so the predecessor is the only signal.
        uint32_t prev = g_window_manager.focused_window_id;
        struct window *a = prev && prev != window->id ? window_manager_find_window(&g_window_manager, prev) : NULL;
        struct view *tab_view = g_window_manager.window_native_tabs && a && a->application == window->application
                                  ? window_manager_find_managed_window(&g_window_manager, a) : NULL;

        uint8_t prev_ordered_in = 1;
        if (tab_view) SLSWindowIsOrderedIn(g_connection, a->id, &prev_ordered_in);

        // NOTE: the predecessor usually leaves the space after this event, which would tile the new
        // tab until the 1325/1326 pair undoes it. A tab bar alone proves nothing, as it can be shown on
        // a standalone window, but a bar with a second tab does -- even in a burst of new tabs.
        bool swapped = tab_view && tab_view->layout != VIEW_FLOAT &&
                       (!prev_ordered_in || window_ax_tab_count(window) > 1) &&
                       tabbed_window_swap(tab_view, a, window);

        bool floated = !swapped && g_window_manager.window_native_tabs &&
                       a && a->application == window->application && window_check_flag(a, WINDOW_FLOAT) &&
                       window_ax_tab_count(window) > 1;
        if (floated) tabbed_window_hand_over_float(a, window);

        if (!swapped && !floated) {
            uint64_t sid;

            if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_DEFAULT) {
                // NOTE: a window is on no space yet at this event, and window_space then guesses the
                // active space of a display resolved from unsettled bounds -- the predecessor names
                // the space the window is about to land on, so prefer it while the query is empty.
                int space_count = 0;
                if (tab_view) window_space_list(window->id, &space_count);
                sid = tab_view && !space_count ? tab_view->sid : window_space(window->id);
            } else if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_FOCUSED) {
                sid = g_space_manager.current_space_id;
            } else /* if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_CURSOR) */ {
                sid = space_manager_cursor_space();
            }

            struct view *view = space_manager_tile_window_on_space(&g_space_manager, window, sid);
            window_manager_add_managed_window(&g_window_manager, window, view);
        }
    }

    if (window_manager_is_window_eligible(window)) {
        event_signal_push(SIGNAL_WINDOW_CREATED, window);
    }

    update_window_notifications();
}

static struct {
    pid_t pid;
    uint64_t time;
} g_tab_closed_float;

#define TAB_PROMOTE_MS 50.0f

static struct {
    uint32_t wid;
    uint64_t time;
} g_tab_promoted;

static EVENT_HANDLER(WINDOW_DESTROYED)
{
    struct window *window = context;
    if (!window || window->id == 0) {
        debug("%s: window has already been destroyed, ignoring event..\n", __FUNCTION__);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application ? window->application->name : "<unknown>", window->id);

    __atomic_store_n(&__last_window_destroy_time, read_os_timer(), __ATOMIC_RELEASE);

    uint32_t wid = window->id;
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    uint64_t sid = view ? view->sid : window_space(wid);

    // NOTE: the 1325/1326 pair normally hands the node to the successor tab before this event, but the
    // pair and the destroy come from different sources -- keep the handover for when the destroy wins.
    if (view && view->layout != VIEW_FLOAT && g_tab_promoted.wid && g_tab_promoted.wid != wid) {
        float dt = elapsed_ms_since(g_tab_promoted.time, read_os_timer());
        struct window *heir = dt < TAB_PROMOTE_MS ? window_manager_find_window(&g_window_manager, g_tab_promoted.wid) : NULL;

        if (heir && heir->application == window->application && tabbed_window_swap(view, window, heir)) {
            g_tab_promoted.wid = 0;
            view = NULL;
        }
    }

    if (!sid && g_window_manager.focused_window_id == wid) {
        sid = g_space_manager.current_space_id;
    }

    bool was_focused = g_window_manager.focused_window_id == wid;
    bool displaced_off_space = false;
    if (!was_focused && g_window_manager.last_window_id == wid && sid) {
        struct window *focused = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        displaced_off_space = !focused || window_space(focused->id) != sid;
    }

    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, wid);
    } else if (g_window_manager.window_native_tabs && window->application && window_check_flag(window, WINDOW_FLOAT)) {
        g_tab_closed_float.pid = window->application->pid;
        g_tab_closed_float.time = read_os_timer();
    }

    if (g_mouse_state.window == window) g_mouse_state.window = NULL;
    if (g_mouse_state.ffm_window_id == wid) g_mouse_state.ffm_window_id = 0;
    if (g_window_manager.scratchpad_showing_wid == wid) g_window_manager.scratchpad_showing_wid = 0;

    if (window->is_eligible) {
        event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
    }

    window_manager_remove_window(&g_window_manager, wid);
    window_unobserve(window);
    window_destroy(window);

    if (was_focused) {
        g_window_manager.focused_window_id = 0;
    }

    if (sid) {
        bool should_focus = space_is_visible(sid) && (was_focused || displaced_off_space);
        window_manager_hand_off_space_focus(&g_window_manager, sid, wid, should_focus);
    }

    update_window_notifications();
}

#define WINDOW_FOCUS_FROM_TAB 1

static bool tabbed_window_follow_float(struct window *window)
{
    // NOTE: the tab comes forward after the destroy when the floating tab was closed.
    if (g_tab_closed_float.pid == window->application->pid) {
        float dt = elapsed_ms_since(g_tab_closed_float.time, read_os_timer());
        g_tab_closed_float.pid = 0;

        if (dt < TAB_SWITCH_PAIR_MS) {
            window_set_flag(window, WINDOW_FLOAT);
            window_clear_flag(window, WINDOW_TAB_MEMBER);
            return true;
        }
    }

    struct window *prev = window_manager_find_window(&g_window_manager, g_window_manager.last_window_id);
    if (!prev || prev == window || prev->application != window->application) return false;
    if (!window_check_flag(prev, WINDOW_FLOAT)) return false;

    uint8_t ordered_in = 0;
    SLSWindowIsOrderedIn(g_connection, prev->id, &ordered_in);
    if (ordered_in) return false;

    tabbed_window_hand_over_float(prev, window);
    return true;
}

static struct window *tabbed_window_find_ordered_out_sibling(struct window *window, uint64_t sid)
{
    int count = 0;
    struct window **list = window_manager_find_application_windows(&g_window_manager, window->application, &count);

    for (int i = 0; i < count; ++i) {
        struct window *candidate = list[i];
        if (!candidate || candidate == window) continue;

        struct view *view = window_manager_find_managed_window(&g_window_manager, candidate);
        if (!view || view->layout == VIEW_FLOAT || view->sid != sid) continue;

        uint8_t ordered_in = 1;
        SLSWindowIsOrderedIn(g_connection, candidate->id, &ordered_in);
        if (!ordered_in) return candidate;
    }

    return NULL;
}

// NOTE: window_space reports a space for a hidden tab, so ordered-in is the only reliable test for one.
// Moving a tab out to its own window posts no create and no 1326 -- 815 is the only signal it happened.
static void tabbed_window_promote(struct window *window)
{
    uint8_t ordered_in = 0;
    SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in);
    if (!ordered_in) return;

    uint64_t sid = window_space(window->id);
    if (!sid) return;

    // NOTE: keep the flag on a window that cannot be managed yet -- a seeded tab reads its eligibility
    // while ordered out, and clearing here would strand it with neither a node nor a later promote.
    if (!window_manager_should_manage_window(window)) return;
    if (tabbed_window_follow_float(window)) return;

    // NOTE: Finder posts WINDOW_FOCUSED / 815 before 1326 arrives. If a same-app managed window on
    // this space is already ordered out, hand its node over in place instead of briefly splitting.
    struct window *sibling = tabbed_window_find_ordered_out_sibling(window, sid);
    if (sibling) {
        struct view *sibling_view = window_manager_find_managed_window(&g_window_manager, sibling);
        if (sibling_view && tabbed_window_swap(sibling_view, sibling, window)) return;
    }

    // NOTE: a detached tab is a standalone window with at most one tab; a window still in a multi-tab
    // group is mid-switch and must keep WINDOW_TAB_MEMBER until 1326 completes the in-place swap.
    if (window_ax_tab_count(window) > 1) return;

    window_clear_flag(window, WINDOW_TAB_MEMBER);
    if (window_manager_find_managed_window(&g_window_manager, window)) return;

    struct view *view = space_manager_tile_window_on_space(&g_space_manager, window, sid);
    window_manager_add_managed_window(&g_window_manager, window, view);
}

// NOTE: merging windows into one group orders each of them out and drops it from the space with no pair
// and no destroy, so a managed window that is no longer ordered in has become a hidden tab and must give
// up its node -- never the focused one, which is the group they merge into and the tab a switch replaces.
static void tabbed_window_demote(struct window *window)
{
    if (g_window_manager.focused_window_id == window->id) return;

    uint8_t ordered_in = 0;
    SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in);
    if (ordered_in) return;

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (!view || view->layout == VIEW_FLOAT) return;

    space_manager_untile_window(view, window);
    window_manager_remove_managed_window(&g_window_manager, window->id);
    window_set_flag(window, WINDOW_TAB_MEMBER);
}

static EVENT_HANDLER(WINDOW_FOCUSED)
{
    __atomic_store_n(&__pending_window_focus, false, __ATOMIC_RELEASE);
    uint32_t window_id = (uint32_t)(intptr_t) context;

    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) {
        window_manager_add_lost_focused_event(&g_window_manager, window_id);
        return;
    }

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window_check_flag(window, WINDOW_MINIMISE)) {
        window_manager_add_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    if (!application_is_frontmost(window->application)) {
        return;
    }

    // NOTE: the tab a swap demoted can still have a plain focus event in flight; letting it land points
    // focused_window_id at a window with no node, and every later tab pairs against that and opens a
    // second one. A hidden tab is never ordered in, so it cannot legitimately hold focus.
    if (param1 != WINDOW_FOCUS_FROM_TAB && window_check_flag(window, WINDOW_TAB_MEMBER)) {
        uint8_t ordered_in = 0;
        SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in);
        if (!ordered_in) return;

        tabbed_window_promote(window);
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);

    if (event_loop_should_skip_window_focus_animation(&window->application->psn, NULL, NULL)) {
        uint64_t sid = window_space(window->id);
        if (sid && !space_is_visible(sid)) {
            SLSSpaceSetFrontPSN(g_connection, sid, window->application->psn);
            space_manager_focus_space_using_gesture(space_display_id(sid), sid);
        }
    }

    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
}

static bool tabbed_window_swap(struct view *view, struct window *a, struct window *b)
{
    struct view *b_view = window_manager_find_managed_window(&g_window_manager, b);
    if ((b_view && b_view != view) ||
        !window_manager_should_manage_window(b) ||
        !view_find_window_node(view, a->id)) {
        debug("%s: %s %d -> %d rejected\n", __FUNCTION__, b->application->name, a->id, b->id);
        return false;
    }

    // NOTE: Finder posts kAXFocusedWindowChanged for a tabbed window, which AppKit suppresses
    // everywhere else, so the incoming tab may already be tiled by the time the pair lands.
    if (b_view) {
        space_manager_untile_window(view, b);
        window_manager_remove_managed_window(&g_window_manager, b->id);
    }

    if (!view_swap_node_window(view, a->id, b->id)) {
        debug("%s: %s %d -> %d rejected\n", __FUNCTION__, b->application->name, a->id, b->id);
        return false;
    }

    window_manager_remove_managed_window(&g_window_manager, a->id);
    window_manager_add_managed_window(&g_window_manager, b, view);
    window_set_flag(a, WINDOW_TAB_MEMBER);
    window_clear_flag(b, WINDOW_TAB_MEMBER);

    // NOTE: the create path pairs a new tab against the focused window, so focus has to follow the swap
    // or the next new tab in that group pairs against a demoted window and opens a second node.
    if (g_window_manager.focused_window_id == a->id) g_window_manager.focused_window_id = b->id;
    if (g_mouse_state.ffm_window_id == a->id) g_mouse_state.ffm_window_id = 0;

    // NOTE: not window_node_flush; snap the incoming tab directly into the node frame.
    struct window_node *node = view_find_window_node(view, b->id);
    if (node) {
        struct area area = node->zoom ? node->zoom->area : node->area;
        window_manager_set_window_frame(b, area.x, area.y, area.w, area.h);
        b->frame = CGRectMake(area.x, area.y, area.w, area.h);
    }

    debug("%s: %s %d -> %d\n", __FUNCTION__, b->application->name, a->id, b->id);
    return true;
}

// NOTE: AppKit posts this instead of kAXFocusedWindowChanged for a tabbed window and names only the
// INCOMING tab; the outgoing one is named by the 1325/1326 pair, which is where the node swap happens.
// An unknown wid is a window still being created -- adopting it here would starve WINDOW_CREATED.
static EVENT_HANDLER(TABBED_WINDOW_FOCUSED)
{
    uint32_t wid = (uint32_t) param1;
    CFRelease(context);

    if (!g_window_manager.window_native_tabs) return;

    debug("%s: %d\n", __FUNCTION__, wid);

    if (!window_manager_find_window(&g_window_manager, wid)) return;

    g_tab_promoted.wid = wid;
    g_tab_promoted.time = read_os_timer();

    event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)(intptr_t) wid, WINDOW_FOCUS_FROM_TAB);
}

static EVENT_HANDLER(WINDOW_MOVED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was moved while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    CGPoint new_origin = window_ax_origin(window);
    if (CGPointEqualToPoint(new_origin, window->frame.origin)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_MOVED, window);
    bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
    window->frame.origin = new_origin;

    if (!windowed_fullscreen) {
        window_clear_flag(window, WINDOW_WINDOWED);

        if (!g_mouse_state.window || g_mouse_state.window != window) {
            struct view *view = window_manager_find_managed_window(&g_window_manager, window);
            if (view) {
                struct window_node *node = view_find_window_node(view, window->id);
                if (node && (AX_DIFF(node->area.x, new_origin.x) ||
                             AX_DIFF(node->area.y, new_origin.y))
                         &&
                   (!node->zoom || AX_DIFF(node->zoom->area.x, new_origin.x) ||
                                   AX_DIFF(node->zoom->area.y, new_origin.y))) {
                    if (space_is_visible(view->sid)) {
                        window_node_flush(node);
                    } else {
                        view_set_flag(view, VIEW_IS_DIRTY);
                    }
                }
            }
        }
    }
}

static EVENT_HANDLER(WINDOW_RESIZED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was resized while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    CGRect new_frame = window_ax_frame(window);
    if (CGRectEqualToRect(new_frame, window->frame)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_RESIZED, window);

    bool was_fullscreen = window_check_flag(window, WINDOW_FULLSCREEN);

    bool is_fullscreen = window_is_fullscreen(window);
    if (is_fullscreen) {
        window_set_flag(window, WINDOW_FULLSCREEN);
    } else {
        window_clear_flag(window, WINDOW_FULLSCREEN);
    }

    if (was_fullscreen != is_fullscreen) {
        window_refresh_ax_properties(window);
    }

    bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
    window->frame = new_frame;

    if (!was_fullscreen && is_fullscreen) {
        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {
            space_manager_untile_window(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);
        }
    } else if (was_fullscreen && !is_fullscreen) {
        window_manager_wait_for_native_fullscreen_transition(window);

        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            struct view *view = space_manager_tile_window_on_space(&g_space_manager, window, window_space(window->id));
            window_manager_add_managed_window(&g_window_manager, window, view);
        }
    } else {
        if (g_mouse_state.current_action == MOUSE_MODE_MOVE && g_mouse_state.window == window) {
            g_mouse_state.window_frame.size = g_mouse_state.window->frame.size;
        }

        if (!windowed_fullscreen) {
            window_clear_flag(window, WINDOW_WINDOWED);

            if (!g_mouse_state.window || g_mouse_state.window != window) {
                struct view *view = window_manager_find_managed_window(&g_window_manager, window);
                if (view) {
                    struct window_node *node = view_find_window_node(view, window->id);
                    if (node && (AX_DIFF(node->area.x, new_frame.origin.x)   ||
                                 AX_DIFF(node->area.y, new_frame.origin.y)   ||
                                 AX_DIFF(node->area.w, new_frame.size.width) ||
                                 AX_DIFF(node->area.h, new_frame.size.height))
                             &&
                       (!node->zoom || AX_DIFF(node->zoom->area.x, new_frame.origin.x)   ||
                                       AX_DIFF(node->zoom->area.y, new_frame.origin.y)   ||
                                       AX_DIFF(node->zoom->area.w, new_frame.size.width) ||
                                       AX_DIFF(node->zoom->area.h, new_frame.size.height))) {
                        if (space_is_visible(view->sid)) {
                            window_node_flush(node);
                        } else {
                            view_set_flag(view, VIEW_IS_DIRTY);
                        }
                    }
                }
            }
        }
    }
}

static EVENT_HANDLER(WINDOW_MINIMISED)
{
    struct window *window = context;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    window_set_flag(window, WINDOW_MINIMISE);
    window_refresh_ax_properties(window);

    if (window->id == g_window_manager.last_window_id) {
        g_window_manager.last_window_id = g_window_manager.focused_window_id;
    }

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, window->id);
    }

    event_signal_push(SIGNAL_WINDOW_MINIMISED, window);
}

static EVENT_HANDLER(WINDOW_DEMINIMISED)
{
    struct window *window = context;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    window_clear_flag(window, WINDOW_MINIMISE);
    window_refresh_ax_properties(window);

    uint64_t sid = space_manager_active_space();
    if (space_manager_is_window_on_space(sid, window)) {
        debug("%s: window %s %d is deminimised on active space\n", __FUNCTION__, window->application->name, window->id);
        if (window_manager_should_manage_window(window) &&
            !window_check_flag(window, WINDOW_TAB_MEMBER) &&
            !window_manager_find_managed_window(&g_window_manager, window)) {
            struct window *last_window = window_manager_find_window(&g_window_manager, g_window_manager.last_window_id);
            uint32_t insertion_point = last_window && last_window->application->pid != window->application->pid ? last_window->id : 0;
            struct view *view = space_manager_tile_window_on_space_with_insertion_point(&g_space_manager, window, sid, insertion_point);
            window_manager_add_managed_window(&g_window_manager, window, view);
        }
    } else {
        debug("%s: window %s %d is deminimised on inactive space\n", __FUNCTION__, window->application->name, window->id);
    }

    if (window_manager_find_lost_focused_event(&g_window_manager, window->id)) {
        event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)(intptr_t) window->id, 0);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
    }

    event_signal_push(SIGNAL_WINDOW_DEMINIMISED, window);
}

static EVENT_HANDLER(WINDOW_TITLE_CHANGED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);

    if (window->title) CFRelease(window->title);

    window->title = window_title(window);

    event_signal_push(SIGNAL_WINDOW_TITLE_CHANGED, window);
}

static EVENT_HANDLER(SLS_WINDOW_VISIBLE)
{
    if (!g_window_manager.window_native_tabs) return;

    uint32_t wid = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (window && window_check_flag(window, WINDOW_TAB_MEMBER)) tabbed_window_promote(window);
}

static struct {
    uint32_t wid;
    uint64_t time;
} g_tab_ordered_in;

static EVENT_HANDLER(SLS_ADDED_TO_SPACE)
{
    if (!g_window_manager.window_native_tabs) return;

    uint32_t wid = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    // NOTE: tearing a tab out puts an untracked drag proxy on the space between the pair, and stashing
    // it would shadow the tab actually coming forward -- only a tracked window can be the incoming one.
    if (!window_manager_find_window(&g_window_manager, wid)) return;

    g_tab_ordered_in.wid = wid;
    g_tab_ordered_in.time = read_os_timer();
}

// NOTE: a hidden tab coming forward is the one thing that pairs a space add with a space removal, but
// both notifications are noisy alone -- a tooltip adds and removes the same wid, a closing window
// repeats the removal -- so the pair is only a tab switch when it names two known windows of one app.
static EVENT_HANDLER(SLS_REMOVED_FROM_SPACE)
{
    if (!g_window_manager.window_native_tabs) return;

    uint32_t wid = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *a = window_manager_find_window(&g_window_manager, wid);
    if (!a) {
        tab_ordered_out_record(wid);
        return;
    }

    uint32_t incoming = g_tab_ordered_in.wid;
    if (incoming && incoming != wid) {
        float dt = elapsed_ms_since(g_tab_ordered_in.time, read_os_timer());
        struct window *b = dt < TAB_SWITCH_PAIR_MS ? window_manager_find_window(&g_window_manager, incoming) : NULL;
        struct view *view = b && b->application == a->application
                              ? window_manager_find_managed_window(&g_window_manager, a) : NULL;

        if (view && view->layout != VIEW_FLOAT) {
            g_tab_ordered_in.wid = 0;
            if (tabbed_window_swap(view, a, b)) return;
        }
    }

    tabbed_window_demote(a);
}

static EVENT_HANDLER(SLS_WINDOW_DESTROYED)
{
    uint32_t wid = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (!window) return;

    if (!window_is_valid(window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, wid);
        return;
    }

    EVENT_HANDLER_WINDOW_DESTROYED(window, 0);
}

static EVENT_HANDLER(SLS_SPACE_CREATED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
    int type = SLSSpaceGetType(g_connection, sid);

    if (type == 0 || type == 4) {
        debug("%s: %lld, %d\n", __FUNCTION__, sid, type);
        space_manager_find_view(&g_space_manager, sid);
        event_signal_push(SIGNAL_SPACE_CREATED, context);
    } else if (type == 3) {
        if (workspace_is_macos_goldengate()) {
            CFStringRef name = SLSSpaceCopyName(g_connection, sid);
            if (!name) return;

            if (CFEqual(name, CFSTR("SpacesBarWindowController"))) {
                g_mission_control_sid = sid;
                event_loop_post(&g_event_loop, MISSION_CONTROL_SHOW_ALL_WINDOWS, NULL, 0);
            }

            CFRelease(name);
        }
    }
}

static EVENT_HANDLER(SLS_SPACE_DESTROYED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
    if (sid == g_mission_control_sid) {
        g_mission_control_sid = 0;
        event_loop_post(&g_event_loop, MISSION_CONTROL_EXIT, NULL, 0);
    } else {
        struct view *view = table_find(&g_space_manager.view, &sid);
        if (view) {
            debug("%s: %lld\n", __FUNCTION__, sid);
            space_manager_remove_label_for_space(&g_space_manager, sid);
            table_remove(&g_space_manager.view, &sid);
            view_destroy(view);
            event_signal_push(SIGNAL_SPACE_DESTROYED, context);
        }
    }
}

static EVENT_HANDLER(SPACE_CHANGED)
{
    g_space_manager.last_space_id = g_space_manager.current_space_id;
    g_space_manager.current_space_id = space_manager_active_space();
    __atomic_store_n(&__last_space_switch_time, read_os_timer(), __ATOMIC_RELEASE);
    __atomic_store_n(&__pending_synthesised_gesture, false, __ATOMIC_RELEASE);

    debug("%s: %lld\n", __FUNCTION__, g_space_manager.current_space_id);
    window_manager_auto_hide_scratchpads(&g_window_manager, 0, g_space_manager.current_space_id, true);
    space_manager_reset_empty_space_focus(g_space_manager.current_space_id, true);
    handle_active_space_changed(g_space_manager.current_space_id);

    event_signal_push(SIGNAL_SPACE_CHANGED, NULL);
}

static EVENT_HANDLER(DISPLAY_CHANGED)
{
    uint32_t new_did = display_manager_active_display_id();
    if (g_display_manager.current_display_id == new_did) {
        debug("%s: newly activated display %d was already active (%d)! ignoring event..\n", __FUNCTION__, g_display_manager.current_display_id, new_did);
        return;
    }

    g_display_manager.last_display_id = g_display_manager.current_display_id;
    g_display_manager.current_display_id = new_did;

    g_space_manager.last_space_id = g_space_manager.current_space_id;
    g_space_manager.current_space_id = display_space_id(g_display_manager.current_display_id);

    uint32_t expected_display_id = space_display_id(g_space_manager.current_space_id);
    if (g_display_manager.current_display_id != expected_display_id) {
        debug("%s: %d %lld did not match %d! ignoring event..\n", __FUNCTION__, g_display_manager.current_display_id, g_space_manager.current_space_id, expected_display_id);
        return;
    }

    debug("%s: %d %lld\n", __FUNCTION__, g_display_manager.current_display_id, g_space_manager.current_space_id);
    window_manager_auto_hide_scratchpads(&g_window_manager, 0, g_space_manager.current_space_id, true);
    handle_active_space_changed(g_space_manager.current_space_id);

    event_signal_push(SIGNAL_DISPLAY_CHANGED, NULL);
}

static EVENT_HANDLER(DISPLAY_ADDED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    space_manager_handle_display_add(&g_space_manager, did);
    window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager, did);
    event_signal_push(SIGNAL_DISPLAY_ADDED, context);
}

static EVENT_HANDLER(DISPLAY_REMOVED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    display_manager_remove_label_for_display(&g_display_manager, did);
    window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager, display_manager_main_display_id());
    event_signal_push(SIGNAL_DISPLAY_REMOVED, context);
}

static EVENT_HANDLER(DISPLAY_MOVED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_DISPLAY_MOVED, context);
}

static EVENT_HANDLER(DISPLAY_RESIZED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    space_manager_mark_spaces_invalid_for_display(&g_space_manager, did);
    event_signal_push(SIGNAL_DISPLAY_RESIZED, context);
}

static EVENT_HANDLER(MOUSE_DOWN)
{
    if (mission_control_is_active())                     goto out;
    if (g_mouse_state.current_action != MOUSE_MODE_NONE) goto out;

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);
    if (!window || window_check_flag(window, WINDOW_FULLSCREEN)) goto out;

    g_mouse_state.window = window;
    g_mouse_state.window_frame = g_mouse_state.window->frame;
    g_mouse_state.down_location = point;
    g_mouse_state.direction = 0;

    int64_t button = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
    uint8_t mod = (uint8_t) param1;

    if (button == kCGMouseButtonLeft && g_mouse_state.modifier == mod) {
        g_mouse_state.current_action = g_mouse_state.action1;
    } else if (button == kCGMouseButtonRight && g_mouse_state.modifier == mod) {
        g_mouse_state.current_action = g_mouse_state.action2;
    }

    if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        CGPoint frame_mid = { CGRectGetMidX(g_mouse_state.window_frame), CGRectGetMidY(g_mouse_state.window_frame) };
        if (point.x < frame_mid.x) g_mouse_state.direction |= HANDLE_LEFT;
        if (point.y < frame_mid.y) g_mouse_state.direction |= HANDLE_TOP;
        if (point.x > frame_mid.x) g_mouse_state.direction |= HANDLE_RIGHT;
        if (point.y > frame_mid.y) g_mouse_state.direction |= HANDLE_BOTTOM;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_UP)
{
    if (mission_control_is_active()) goto out;
    if (!g_mouse_state.window)       goto res;

    if (!window_is_valid(g_mouse_state.window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto err;
    }

    if (window_check_flag(g_mouse_state.window, WINDOW_FULLSCREEN)) {
        debug("%s: %d is transitioning into native-fullscreen mode, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto err;
    }

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    struct view *src_view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    if (!src_view) goto err;

    struct mouse_window_info info;
    mouse_window_info_populate(&g_mouse_state, &info);

    if (info.changed_position && !info.changed_size) {
        uint64_t cursor_sid = display_space_id(display_manager_point_display_id(point));
        struct view *dst_view = space_manager_find_view(&g_space_manager, cursor_sid);

        struct window *window = window_manager_find_window_at_point_filtering_window(&g_window_manager, point, g_mouse_state.window->id);
        if (!window) window = window_manager_find_window_at_point(&g_window_manager, point);
        if (window == g_mouse_state.window) window = NULL;

        struct window_node *a_node = view_find_window_node(src_view, g_mouse_state.window->id);
        struct window_node *b_node = window ? view_find_window_node(dst_view, window->id) : NULL;

        if (a_node && b_node && a_node != b_node) {
            enum mouse_drop_action drop_action = mouse_determine_drop_action(&g_mouse_state, a_node, window, point);
            switch (drop_action) {
            case MOUSE_DROP_ACTION_STACK: {
                mouse_drop_action_stack(&g_window_manager, src_view, g_mouse_state.window, dst_view, window);
            } break;
            case MOUSE_DROP_ACTION_SWAP: {
                mouse_drop_action_swap(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window);
            } break;
            case MOUSE_DROP_ACTION_WARP_TOP: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_WARP_RIGHT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_BOTTOM: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_LEFT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_NONE: {
                /* silence compiler warning.. */
            } break;
            }
        } else if (a_node) {
            mouse_drop_no_target(&g_space_manager, &g_window_manager, src_view, dst_view, g_mouse_state.window, a_node);
        }
    } else if (info.changed_position || info.changed_size) {
        mouse_drop_try_adjust_bsp_grid(&g_window_manager, src_view, g_mouse_state.window, &info);
    }

err:
    g_mouse_state.window = NULL;
res:
    g_mouse_state.current_action = MOUSE_MODE_NONE;
out:
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_DRAGGED)
{
    if (mission_control_is_active()) goto out;
    if (!g_mouse_state.window)       goto out;

    if (!window_is_valid(g_mouse_state.window)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        g_mouse_state.window = NULL;
        g_mouse_state.current_action = MOUSE_MODE_NONE;
        CFRelease(context);
        return;
    }

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    if (g_mouse_state.current_action == MOUSE_MODE_MOVE) {
        CGPoint new_point = { g_mouse_state.window_frame.origin.x + (point.x - g_mouse_state.down_location.x),
                              g_mouse_state.window_frame.origin.y + (point.y - g_mouse_state.down_location.y) };

        uint32_t did = display_manager_point_display_id(new_point);
        if (did) {
            CGRect bounds = display_bounds_constrained(did, false);
            if (new_point.y < bounds.origin.y) new_point.y = bounds.origin.y;
        }

        window_manager_move_window(g_mouse_state.window, new_point.x, new_point.y);
    } else if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        uint64_t event_time = read_os_timer();
        float dt = elapsed_ms_since(g_mouse_state.last_moved_time, event_time);
        if (dt < 67.67f) goto out;

        int dx = point.x - g_mouse_state.down_location.x;
        int dy = point.y - g_mouse_state.down_location.y;

        window_manager_resize_window_relative_internal(g_mouse_state.window, g_mouse_state.window->frame, g_mouse_state.direction, dx, dy, false);

        g_mouse_state.last_moved_time = event_time;
        g_mouse_state.down_location = point;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_MOVED)
{
    if (g_window_manager.ffm_mode == FFM_DISABLED) goto out;
    if (mission_control_is_active())               goto out;
    if (g_mouse_state.ffm_window_id)               goto out;

    if (__atomic_load_n(&__pending_gesture, __ATOMIC_ACQUIRE)) goto out;
    uint64_t last_gesture_time = __atomic_load_n(&__last_gesture_time, __ATOMIC_ACQUIRE);
    float dt = elapsed_ms_since(last_gesture_time, read_os_timer());
    if (dt < 1250.0f) goto out;

    CGPoint point = CGEventGetLocation(context);
    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);

    if (window) {
        if (window->id == g_window_manager.focused_window_id) goto out;
        if (window_check_flag(window, WINDOW_TAB_MEMBER))     goto out;

        // NOTE: while a same-app tab swap is in flight (between focus arriving on the incoming tab
        // and 1326 swapping the node), do not focus the outgoing sibling back under the cursor.
        struct window *focused = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused && focused->application == window->application && window_check_flag(focused, WINDOW_TAB_MEMBER)) goto out;

        if (!window_manager_is_window_eligible(window))       goto out;

        if (g_window_manager.ffm_mode == FFM_AUTOFOCUS) {

            //
            // NOTE(asmvik): Look for a window with role AXSheet or AXDrawer
            // and forward focus to it because we are not allowed to focus the main
            // window in these cases.
            //

            CFArrayRef window_list = SLSCopyAssociatedWindows(g_connection, window->id);
            if (window_list) {
                int window_count = CFArrayGetCount(window_list);

                uint32_t child_wid;
                for (int i = 0; i < window_count; ++i) {
                    CFNumberGetValue(CFArrayGetValueAtIndex(window_list, i), kCFNumberSInt32Type, &child_wid);
                    struct window *child = window_manager_find_window(&g_window_manager, child_wid);
                    if (!child) continue;

                    CFTypeRef role = window_role(child);
                    if (!role) continue;

                    bool valid = CFEqual(role, kAXSheetRole) || CFEqual(role, kAXDrawerRole);
                    CFRelease(role);

                    if (valid) {
                        window = child;
                        break;
                    }
                }

                CFRelease(window_list);
            }

            window_manager_focus_window_without_raise(&window->application->psn, window->id);
            g_mouse_state.ffm_window_id = window->id;
        } else if (g_window_manager.ffm_mode == FFM_AUTORAISE) {

            //
            // NOTE(asmvik): If any **floating** window would be fully occluded by
            // autoraising the window below the cursor we do not actually perform the
            // focus change, as it is likely that the user is trying to reach for the
            // smaller window that sits on top of the window we would otherwise raise.
            //

            bool occludes_window = false;

            int window_count;
            uint32_t *window_list = space_window_list(g_space_manager.current_space_id, &window_count, false);

            if (window_list) {
                for (int i = 0; i < window_count; ++i) {
                    uint32_t wid = window_list[i];
                    if (wid == window->id) break;

                    struct window *sub_window = window_manager_find_window(&g_window_manager, wid);
                    if (!sub_window) continue;

                    if (!window_check_flag(sub_window, WINDOW_FLOAT))                     continue;
                    if (window_level(window->id) != window_level(sub_window->id))         continue;
                    if (window_sub_level(window->id) != window_sub_level(sub_window->id)) continue;

                    if (CGRectContainsRect(window->frame, sub_window->frame)) {
                        occludes_window = true;
                        break;
                    }
                }
            }

            if (!occludes_window) {
                window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
                g_mouse_state.ffm_window_id = window->id;
            }
        }
    } else {
        uint32_t cursor_did = display_manager_point_display_id(point);
        if (g_display_manager.current_display_id == cursor_did) goto out;

        CGRect bounds = display_bounds_constrained(cursor_did, false);
        if (!cgrect_contains_point(bounds, point)) goto out;

        uint32_t wid = display_manager_focus_display_with_window_at_point(point);
        if (!wid) display_manager_set_active_display_id(cursor_did);
        g_mouse_state.ffm_window_id = wid;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_ALL_WINDOWS)
{
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_FRONT_WINDOWS)
{
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_DESKTOP)
{
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_DESKTOP;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_ENTER)
{
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW;

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, MISSION_CONTROL_CHECK_FOR_EXIT, NULL, 0);
    });

    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_CHECK_FOR_EXIT)
{
    if (!mission_control_is_active()) return;

    CFArrayRef window_list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 0);
    if (!window_list) return;
    int window_count = CFArrayGetCount(window_list);
    bool found = false;

    for (int i = 0; i < window_count; ++i) {
        CFDictionaryRef dictionary = CFArrayGetValueAtIndex(window_list, i);

        CFStringRef name = CFDictionaryGetValue(dictionary, kCGWindowName);
        if (name) continue;

        CFStringRef owner = CFDictionaryGetValue(dictionary, kCGWindowOwnerName);
        if (!owner) continue;

        CFNumberRef layer_ref = CFDictionaryGetValue(dictionary, kCGWindowLayer);
        if (!layer_ref) continue;

        uint64_t layer = 0;
        CFNumberGetValue(layer_ref, CFNumberGetType(layer_ref), &layer);
        if (layer != 18) continue;

        if (CFEqual(CFSTR("Dock"), owner)) {
            found = true;
            break;
        }
    }

    if (found) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            event_loop_post(&g_event_loop, MISSION_CONTROL_CHECK_FOR_EXIT, NULL, 0);
        });
    } else {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.0f), dispatch_get_main_queue(), ^{
            event_loop_post(&g_event_loop, MISSION_CONTROL_EXIT, NULL, 0);
        });
    }

    CFRelease(window_list);
}

static EVENT_HANDLER(MISSION_CONTROL_EXIT)
{
    debug("%s:\n", __FUNCTION__);

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(g_space_manager.current_space_id) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    if (g_mission_control_mode == MISSION_CONTROL_MODE_SHOW || g_mission_control_mode == MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS) {
        window_manager_correct_for_mission_control_changes(&g_space_manager, &g_window_manager);
    }

    event_signal_push(SIGNAL_MISSION_CONTROL_EXIT, (void*)(uintptr_t)g_mission_control_mode);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
}

static EVENT_HANDLER(DOCK_DID_RESTART)
{
    debug("%s:\n", __FUNCTION__);

    mission_control_unobserve();
    mission_control_observe();

    event_signal_push(SIGNAL_DOCK_DID_RESTART, NULL);
}

static enum ffm_mode ffm_value;
static int is_menu_open = 0;

static EVENT_HANDLER(MENU_OPENED)
{
    debug("%s\n", __FUNCTION__);
    ++is_menu_open;

    if (is_menu_open == 1) {
        ffm_value = g_window_manager.ffm_mode;
        g_window_manager.ffm_mode = FFM_DISABLED;
    }
}

static EVENT_HANDLER(MENU_CLOSED)
{
    debug("%s\n", __FUNCTION__);
    --is_menu_open;

    if (is_menu_open == 0) {
        g_window_manager.ffm_mode = ffm_value;
    } else if (is_menu_open < 0) {
        is_menu_open = 0;
    }
}

static EVENT_HANDLER(MENU_BAR_HIDDEN_CHANGED)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_MENU_BAR_HIDDEN_CHANGED, NULL);
}

static EVENT_HANDLER(DOCK_DID_CHANGE_PREF)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_DOCK_DID_CHANGE_PREF, NULL);
}

static EVENT_HANDLER(SYSTEM_WOKE)
{
    debug("%s:\n", __FUNCTION__);

    struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
    if (focused_window) {
        window_manager_centre_mouse(&g_window_manager, focused_window);
    }

    event_signal_push(SIGNAL_SYSTEM_WOKE, NULL);
}

static EVENT_HANDLER(DAEMON_MESSAGE)
{
    TIME_FUNCTION;

    FILE *rsp         = NULL;
    int bytes_read    = 0;
    int bytes_to_read = 0;

    if (read(param1, &bytes_to_read, sizeof(int)) == sizeof(int) &&
        bytes_to_read > 0 && (uint64_t)bytes_to_read <= MEGABYTES(1)) {
        char *message = ts_alloc_unaligned((uint64_t)bytes_to_read + 2);

        do {
            ssize_t cur_read = read(param1, message + bytes_read, (size_t)(bytes_to_read - bytes_read));
            if (cur_read < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (cur_read == 0) break;

            bytes_read += (int)cur_read;
        } while (bytes_read < bytes_to_read);

        message[bytes_to_read] = '\0';
        message[bytes_to_read + 1] = '\0';

        if ((bytes_read == bytes_to_read) && (rsp = fdopen(param1, "w"))) {
            debug_message(__FUNCTION__, message);
            handle_message(rsp, message);

            fflush(rsp);
            fclose(rsp);

            return;
        }
    }

    socket_close(param1);
}
#pragma clang diagnostic pop

static void *event_loop_run(void *context)
{
    struct event *head, *next;
    struct event_loop *event_loop = context;

    while (event_loop->is_running) {
        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];

        for (;;) {
            profile_begin();

            head = event_loop->head;
            next = __atomic_load_n(&head->next, __ATOMIC_ACQUIRE);
            if (!next) goto empty;
            event_loop->head = next;

            switch (next->type) {
#define EVENT_TYPE_ENTRY(value) case value: EVENT_HANDLER_##value(next->context, next->param1); break;
                EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
            }

            event_signal_flush();
            ts_reset();

            profile_end_and_print();
        }

empty:
        [pool drain];
        dispatch_semaphore_wait(event_loop->semaphore, DISPATCH_TIME_FOREVER);
    }

    return NULL;
}

void event_loop_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    struct event *tail, *new_tail;

    new_tail = memory_pool_push(&event_loop->pool, sizeof(struct event));
    new_tail->type = type;
    new_tail->param1 = param1;
    new_tail->context = context;
    new_tail->next = NULL;

    for (;;) {
        tail = __atomic_load_n(&event_loop->tail, __ATOMIC_ACQUIRE);
        struct event *expected = NULL;
        if (__atomic_compare_exchange_n(&tail->next, &expected, new_tail, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {
            break;
        }
        if (expected) {
            __atomic_compare_exchange_n(&event_loop->tail, &tail, expected, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
        }
    }
    __atomic_compare_exchange_n(&event_loop->tail, &tail, new_tail, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);

    dispatch_semaphore_signal(event_loop->semaphore);
}

bool event_loop_begin(struct event_loop *event_loop)
{
    if (!memory_pool_init(&event_loop->pool, KILOBYTES(512))) return false;

    event_loop->semaphore = dispatch_semaphore_create(0);
    if (!event_loop->semaphore) {
        munmap(event_loop->pool.memory, event_loop->pool.size + (uint64_t)getpagesize());
        event_loop->pool.memory = NULL;
        event_loop->pool.size = 0;
        return false;
    }

    event_loop->head = memory_pool_push(&event_loop->pool, sizeof(struct event));
    event_loop->head->next = NULL;
    event_loop->tail = event_loop->head;

    event_loop->is_running = true;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
    int err = pthread_create(&event_loop->thread, &attr, &event_loop_run, event_loop);
    pthread_attr_destroy(&attr);

    if (err != 0) {
        event_loop->is_running = false;
        dispatch_release(event_loop->semaphore);
        event_loop->semaphore = NULL;
        munmap(event_loop->pool.memory, event_loop->pool.size + (uint64_t)getpagesize());
        event_loop->pool.memory = NULL;
        event_loop->pool.size = 0;
        return false;
    }

    return true;
}
