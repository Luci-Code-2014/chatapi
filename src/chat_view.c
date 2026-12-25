#include "chat_view.h"
#include "i18n.h"
#include "db.h"
#include "chat_session.h"
#include "sidebar.h"
#include "markdown.h"
#include "text_redraw.h"
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>
#include <string.h>
#include <math.h>
#include <glib/gstdio.h>

static GtkWidget *msg_box = NULL;
static GtkWidget *msg_scrolled = NULL;
static GtkWidget *input_scroll = NULL;
static GtkWidget *input_view = NULL;
static GtkWidget *title_label = NULL;
static GtkWidget *context_label = NULL;
static GtkWidget *search_btn = NULL;
static gboolean search_enabled = TRUE;
static sqlite3 *current_db = NULL;
static GListStore *current_store = NULL;
static GtkWidget *current_sidebar = NULL;
static int current_session_id = -1;
static gboolean auto_scroll = TRUE;
static gboolean scrolling_to_bottom = FALSE;
static gboolean loading_session = FALSE;
static guint load_scroll_generation = 0;
static double last_scroll_max = -1.0;

typedef struct {
    double start;
    double target;
    gint64 start_time;
    guint duration_ms;
    guint generation;
} ScrollAnimation;

static guint scroll_animation_generation = 0;

static gboolean scroll_animation_tick(GtkWidget *widget, GdkFrameClock *frame_clock, gpointer user_data) {
    (void)frame_clock;
    ScrollAnimation *anim = (ScrollAnimation *)user_data;
    if (!anim || !GTK_IS_SCROLLED_WINDOW(widget)) return G_SOURCE_REMOVE;
    if (anim->generation != scroll_animation_generation) {
        g_free(anim);
        return G_SOURCE_REMOVE;
    }
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(widget));
    if (!adj) {
        g_free(anim);
        return G_SOURCE_REMOVE;
    }
    gint64 now = g_get_monotonic_time();
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    anim->target = max_value;
    double elapsed_ms = (double)(now - anim->start_time) / 1000.0;
    double progress = elapsed_ms / (double)anim->duration_ms;
    if (progress >= 1.0) {
        scrolling_to_bottom = TRUE;
        gtk_adjustment_set_value(adj, anim->target);
        scrolling_to_bottom = FALSE;
        anim->generation = 0;
        g_free(anim);
        return G_SOURCE_REMOVE;
    }
    if (progress < 0.0) progress = 0.0;
    double eased = 1.0 - pow(1.0 - progress, 3.0);
    double value = anim->start + (anim->target - anim->start) * eased;
    scrolling_to_bottom = TRUE;
    gtk_adjustment_set_value(adj, value);
    scrolling_to_bottom = FALSE;
    return G_SOURCE_CONTINUE;
}

static void scroll_to_bottom_animated(void) {
    if (!msg_box || !msg_scrolled) return;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(msg_scrolled));
    if (!adj) return;
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    double current = gtk_adjustment_get_value(adj);
    if (fabs(current - max_value) < 1.0) {
        scrolling_to_bottom = TRUE;
        gtk_adjustment_set_value(adj, max_value);
        scrolling_to_bottom = FALSE;
        return;
    }
    scroll_animation_generation++;
    ScrollAnimation *anim = g_new0(ScrollAnimation, 1);
    anim->start = current;
    anim->target = max_value;
    anim->start_time = g_get_monotonic_time();
    anim->duration_ms = 180;
    anim->generation = scroll_animation_generation;
    gtk_widget_add_tick_callback(msg_scrolled, scroll_animation_tick, anim, NULL);
}

static void update_chat_title_label(const char *title);
static char *session_name_by_id(int session_id);
static void update_context_length_for_session(int session_id);

static void scroll_to_bottom(void) {
    if (!auto_scroll || !msg_box || !msg_scrolled) return;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(msg_scrolled));
    if (!adj) return;
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    scrolling_to_bottom = TRUE;
    gtk_adjustment_set_value(adj, max_value);
    scrolling_to_bottom = FALSE;
}

static void on_msg_adjustment_value_changed(GtkAdjustment *adj, gpointer user_data) {
    (void)user_data;
    if (scrolling_to_bottom) return;
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    if (last_scroll_max < 0 || fabs(max_value - last_scroll_max) > 0.001) {
        last_scroll_max = max_value;
        return;
    }
    if (max_value <= 0) {
        auto_scroll = TRUE;
        return;
    }
    double value = gtk_adjustment_get_value(adj);
    if (loading_session) {
        if (value >= max_value - 4.0) {
            auto_scroll = TRUE;
            return;
        }
        loading_session = FALSE;
        auto_scroll = FALSE;
        return;
    }
    auto_scroll = (value >= max_value - 4.0);
}

static gboolean on_scroll_tick(GtkWidget *widget, GdkFrameClock *frame_clock, gpointer user_data) {
    (void)frame_clock;
    (void)user_data;
    if (!auto_scroll || !loading_session) return G_SOURCE_CONTINUE;
    if (!GTK_IS_SCROLLED_WINDOW(widget)) return G_SOURCE_CONTINUE;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(widget));
    if (!adj) return G_SOURCE_CONTINUE;
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    if (max_value <= 0) return G_SOURCE_CONTINUE;
    last_scroll_max = max_value;
    double value = gtk_adjustment_get_value(adj);
    if (value < max_value - 0.5) {
        scrolling_to_bottom = TRUE;
        gtk_adjustment_set_value(adj, max_value);
        scrolling_to_bottom = FALSE;
    }
    return G_SOURCE_CONTINUE;
}

static void on_msg_adjustment_changed(GtkAdjustment *adj, gpointer user_data) {
    (void)user_data;
    if (loading_session) auto_scroll = TRUE;
    double max_value = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
    if (max_value < 0) max_value = 0;
    last_scroll_max = max_value;
    if (!auto_scroll || scrolling_to_bottom) return;
    scrolling_to_bottom = TRUE;
    gtk_adjustment_set_value(adj, max_value);
    scrolling_to_bottom = FALSE;
}

static void clear_msg_box(void) {
    if (!msg_box) return;
    GtkWidget *child = gtk_widget_get_first_child(msg_box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(msg_box), child);
        child = next;
    }
}

static void on_regenerate_clicked(GtkButton *btn, gpointer user_data);

static void set_message_actions_visible(GtkWidget *item, gboolean visible) {
    if (!item) return;
    GtkWidget *row = g_object_get_data(G_OBJECT(item), "message-actions");
    if (!row) return;
    for (GtkWidget *child = gtk_widget_get_first_child(row); child;
         child = gtk_widget_get_next_sibling(child)) {
        gtk_widget_set_can_target(child, visible);
        if (visible) {
            gtk_widget_add_css_class(child, "visible");
        } else {
            gtk_widget_remove_css_class(child, "visible");
        }
    }
}

static void on_message_pointer_enter(GtkEventControllerMotion *controller, double x, double y, gpointer user_data) {
    (void)controller; (void)x; (void)y;
    set_message_actions_visible(GTK_WIDGET(user_data), TRUE);
}

static void on_message_pointer_leave(GtkEventControllerMotion *controller, gpointer user_data) {
    (void)controller;
    set_message_actions_visible(GTK_WIDGET(user_data), FALSE);
}

static GtkWidget *get_message_actions_row(GtkWidget *item) {
    GtkWidget *row = g_object_get_data(G_OBJECT(item), "message-actions");
    if (row) return row;
    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(row, "msg-actions");
    gtk_widget_set_halign(row, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(item), row);
    g_object_set_data(G_OBJECT(item), "message-actions", row);

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(on_message_pointer_enter), item);
    g_signal_connect(motion, "leave", G_CALLBACK(on_message_pointer_leave), item);
    gtk_widget_add_controller(item, motion);
    return row;
}

static void on_copy_clicked(GtkButton *btn, gpointer user_data) {
    (void)user_data;
    const char *text = g_object_get_data(G_OBJECT(btn), "copy-text");
    if (!text) return;
    GdkClipboard *clipboard = gdk_display_get_clipboard(gdk_display_get_default());
    if (clipboard) gdk_clipboard_set_text(clipboard, text);
}

static GtkWidget *create_message_action_button(const char *label) {
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(btn, "regenerate-btn");
    gtk_widget_add_css_class(btn, "msg-action-btn");
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_set_halign(btn, GTK_ALIGN_START);
    gtk_widget_set_can_target(btn, FALSE);
    return btn;
}

static void add_message_actions(GtkWidget *body, int message_id, const char *raw_content, gboolean is_assistant) {
    if (!body) return;
    GtkWidget *item = g_object_get_data(G_OBJECT(body), "message-item");
    if (!item || g_object_get_data(G_OBJECT(item), "message-actions")) return;

    GtkWidget *row = get_message_actions_row(item);
    const char *raw = raw_content ? raw_content : "";

    GtkWidget *copy_btn = create_message_action_button(i18n_get("copy_plain"));
    char *plain = is_assistant ? markdown_to_plain_text(raw) : g_strdup(raw);
    g_object_set_data_full(G_OBJECT(copy_btn), "copy-text", plain, g_free);
    g_signal_connect(copy_btn, "clicked", G_CALLBACK(on_copy_clicked), NULL);
    gtk_box_append(GTK_BOX(row), copy_btn);

    GtkWidget *raw_btn = create_message_action_button(i18n_get("copy_raw"));
    g_object_set_data_full(G_OBJECT(raw_btn), "copy-text", g_strdup(raw), g_free);
    g_signal_connect(raw_btn, "clicked", G_CALLBACK(on_copy_clicked), NULL);
    gtk_box_append(GTK_BOX(row), raw_btn);

    if (is_assistant && message_id > 0) {
        g_object_set_data(G_OBJECT(item), "message-id", GINT_TO_POINTER(message_id));
        GtkWidget *regen_btn = create_message_action_button(i18n_get("regenerate"));
        g_signal_connect(regen_btn, "clicked", G_CALLBACK(on_regenerate_clicked), item);
        gtk_box_append(GTK_BOX(row), regen_btn);
        g_object_set_data(G_OBJECT(item), "regenerate-button", regen_btn);
    }
}

static GtkWidget *append_message(const char *role, const char *content) {
    if (!msg_box) return NULL;

    gboolean is_user = g_strcmp0(role, "user") == 0;
    GtkWidget *item = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_halign(item, is_user ? GTK_ALIGN_END : GTK_ALIGN_START);

    GtkWidget *bubble = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_halign(bubble, is_user ? GTK_ALIGN_END : GTK_ALIGN_START);
    gtk_widget_add_css_class(bubble, is_user ? "msg-user" : "msg-assistant");

    GtkWidget *body;
    if (is_user) {
        body = gtk_label_new(content ? content : "");
        gtk_label_set_wrap(GTK_LABEL(body), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(body), 60);
        gtk_label_set_xalign(GTK_LABEL(body), 0.0);
        gtk_label_set_selectable(GTK_LABEL(body), TRUE);
        gtk_widget_set_halign(body, GTK_ALIGN_START);
        gtk_box_append(GTK_BOX(bubble), body);
    } else {
        body = markdown_view_new();
        markdown_view_set_markdown(body, content ? content : "");
        gtk_box_append(GTK_BOX(bubble), body);
    }

    gtk_box_append(GTK_BOX(item), bubble);
    g_object_set_data(G_OBJECT(body), "message-item", item);
    gtk_box_append(GTK_BOX(msg_box), item);
    scroll_to_bottom();
    return body;
}

static void on_db_message(int id, const char *role, const char *content, gpointer user_data) {
    (void)user_data;
    gboolean is_assistant = (g_strcmp0(role, "assistant") == 0);
    GtkWidget *body = append_message(role, content);
    add_message_actions(body, is_assistant ? id : 0, content, is_assistant);
}

static const char *http_status_reason(guint status) {
    switch (status) {
        case 400: return "Invalid Format";
        case 401: return "Authentication Fails";
        case 402: return "Insufficient Balance";
        case 408: return "Request Timeout";
        case 413: return "Request Too Large";
        case 422: return "Invalid Parameters";
        case 429: return "Rate Limit Reached";
        case 500: return "Server Error";
        case 503: return "Server Overloaded";
        case 504: return "Gateway Timeout";
        default: return "";
    }
}

static char *http_error_message_for_status(guint status) {
    switch (status) {
        case 400: return g_strdup(i18n_get("http_error_400"));
        case 401: return g_strdup(i18n_get("http_error_401"));
        case 402: return g_strdup(i18n_get("http_error_402"));
        case 408: return g_strdup(i18n_get("http_error_408"));
        case 413: return g_strdup(i18n_get("http_error_413"));
        case 422: return g_strdup(i18n_get("http_error_422"));
        case 429: return g_strdup(i18n_get("http_error_429"));
        case 500: return g_strdup(i18n_get("http_error_500"));
        case 503: return g_strdup(i18n_get("http_error_503"));
        case 504: return g_strdup(i18n_get("http_error_504"));
        default: return g_strdup(i18n_get("http_error_unknown"));
    }
}

static char *parse_api_error_message(const char *body) {
    if (!body || !*body) return NULL;
    JsonParser *parser = json_parser_new();
    char *message = NULL;
    if (json_parser_load_from_data(parser, body, -1, NULL)) {
        JsonNode *root = json_parser_get_root(parser);
        if (root && JSON_NODE_HOLDS_OBJECT(root)) {
            JsonObject *obj = json_node_get_object(root);
            if (json_object_has_member(obj, "error")) {
                JsonNode *err_node = json_object_get_member(obj, "error");
                if (err_node && JSON_NODE_HOLDS_OBJECT(err_node)) {
                    JsonObject *err = json_node_get_object(err_node);
                    if (json_object_has_member(err, "message")) {
                        const char *msg = json_object_get_string_member(err, "message");
                        if (msg && *msg) message = g_strdup(msg);
                    }
                } else if (err_node && JSON_NODE_HOLDS_VALUE(err_node) &&
                           json_node_get_value_type(err_node) == G_TYPE_STRING) {
                    const char *msg = json_node_get_string(err_node);
                    if (msg && *msg) message = g_strdup(msg);
                }
            }
        }
    }
    g_object_unref(parser);
    return message;
}

static void append_http_error_message(const char *message, guint status) {
    if (!msg_box) return;

    GtkWidget *bubble = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_halign(bubble, GTK_ALIGN_START);
    gtk_widget_add_css_class(bubble, "msg-assistant");

    if (message && *message) {
        GtkWidget *body = markdown_view_new();
        markdown_view_set_markdown(body, message);
        gtk_box_append(GTK_BOX(bubble), body);
    }

    const char *reason = http_status_reason(status);
    char *status_text = reason && *reason
        ? g_strdup_printf("HTTP %u %s", status, reason)
        : g_strdup_printf("HTTP %u", status);
    GtkWidget *status_label = gtk_label_new(status_text);
    g_free(status_text);
    gtk_label_set_xalign(GTK_LABEL(status_label), 0.0f);
    gtk_widget_set_halign(status_label, GTK_ALIGN_START);
    gtk_widget_add_css_class(status_label, "msg-http-error");
    gtk_box_append(GTK_BOX(bubble), status_label);

    gtk_box_append(GTK_BOX(msg_box), bubble);
    scroll_to_bottom();
}

static void on_code_lines_changed(GObject *manager, gpointer user_data) {
    (void)manager;
    (void)user_data;
    if (current_session_id > 0) {
        chat_view_load_session(current_session_id);
    }
}

void chat_view_set_context(sqlite3 *db, GListStore *session_store) {
    current_db = db;
    current_store = session_store;
    g_signal_connect(i18n_get_manager(), "code-lines-changed",
                     G_CALLBACK(on_code_lines_changed), NULL);
}

void chat_view_set_sidebar(GtkWidget *sidebar) {
    current_sidebar = sidebar;
}

static gboolean session_is_visible(int session_id) {
    if (session_id <= 0 || !current_store) return FALSE;
    guint n = g_list_model_get_n_items(G_LIST_MODEL(current_store));
    for (guint i = 0; i < n; i++) {
        ChatSession *s = g_list_model_get_item(G_LIST_MODEL(current_store), i);
        if (chat_session_get_id(s) == session_id) {
            g_object_unref(s);
            return TRUE;
        }
        g_object_unref(s);
    }
    return FALSE;
}

static gboolean scroll_to_bottom_after_load(gpointer user_data) {
    guint generation = GPOINTER_TO_UINT(user_data);
    if (generation != load_scroll_generation) return G_SOURCE_REMOVE;
    auto_scroll = TRUE;
    scroll_to_bottom();
    return G_SOURCE_REMOVE;
}

static gboolean finish_scroll_after_load(gpointer user_data) {
    guint generation = GPOINTER_TO_UINT(user_data);
    if (generation != load_scroll_generation) return G_SOURCE_REMOVE;
    auto_scroll = TRUE;
    scroll_to_bottom();
    return G_SOURCE_REMOVE;
}

gboolean chat_view_is_new_session(void) {
    return current_session_id <= 0;
}

gboolean chat_view_is_current_session(int session_id) {
    return session_id > 0 && current_session_id == session_id;
}

void chat_view_load_session(int session_id) {
    current_session_id = session_id;
    char *name = session_name_by_id(session_id);
    update_chat_title_label(name);
    g_free(name);
    update_context_length_for_session(session_id);
    loading_session = TRUE;
    auto_scroll = TRUE;
    last_scroll_max = -1.0;
    load_scroll_generation++;
    clear_msg_box();
    if (current_db && session_id > 0) {
        db_get_messages(current_db, session_id, on_db_message, NULL);
    }
    gtk_widget_queue_resize(msg_box);
    scroll_to_bottom();
    guint generation = load_scroll_generation;
    g_timeout_add(0, scroll_to_bottom_after_load, GUINT_TO_POINTER(generation));
    g_timeout_add(60, scroll_to_bottom_after_load, GUINT_TO_POINTER(generation));
    g_timeout_add(250, finish_scroll_after_load, GUINT_TO_POINTER(generation));
}

static char *read_api_key(void) {
    const char *config_dir = g_get_user_config_dir();
    char *path = g_build_filename(config_dir, "chatapi", "api.json", NULL);
    char *key = NULL;

    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        JsonParser *parser = json_parser_new();
        GError *error = NULL;
        if (json_parser_load_from_file(parser, path, &error)) {
            JsonNode *root = json_parser_get_root(parser);
            if (JSON_NODE_HOLDS_OBJECT(root)) {
                JsonObject *obj = json_node_get_object(root);
                if (json_object_has_member(obj, "api_key")) {
                    key = g_strdup(json_object_get_string_member(obj, "api_key"));
                }
            }
        }
        if (error) g_error_free(error);
        g_object_unref(parser);
    }
    g_free(path);
    return key;
}

static char *read_system_prompt(void) {
    char *path = g_build_filename(g_get_user_config_dir(), "chatapi", "system_prompt.txt", NULL);
    char *content = NULL;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        GError *error = NULL;
        if (!g_file_get_contents(path, &content, NULL, &error)) {
            if (error) g_error_free(error);
        }
    }
    g_free(path);
    return content;
}

static gboolean is_first_message(int session_id) {
    if (!current_db || session_id <= 0) return FALSE;
    const char *sql = "SELECT COUNT(*) FROM messages WHERE session_id = ?";
    sqlite3_stmt *stmt;
    gboolean first = TRUE;
    if (sqlite3_prepare_v2(current_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, session_id);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            first = (sqlite3_column_int(stmt, 0) == 0);
        }
        sqlite3_finalize(stmt);
    }
    return first;
}

static void on_history_message(int id, const char *role, const char *content, gpointer user_data) {
    (void)id;
    JsonBuilder *jb = (JsonBuilder *)user_data;
    json_builder_begin_object(jb);
    json_builder_set_member_name(jb, "role");
    json_builder_add_string_value(jb, role);
    json_builder_set_member_name(jb, "content");
    json_builder_add_string_value(jb, content);
    json_builder_end_object(jb);
}

static void update_chat_title_label(const char *title) {
    if (!title_label) return;
    GtkWidget *bar = gtk_widget_get_parent(title_label);
    gboolean has_title = (title && *title);
    gboolean has_context = context_label &&
        gtk_widget_get_visible(gtk_widget_get_parent(context_label));
    if (bar) gtk_widget_set_visible(bar, has_title || has_context);
    gtk_label_set_text(GTK_LABEL(title_label), has_title ? title : "");
}

static int estimate_tokens_from_text(const char *text) {
    if (!text || !*text) return 0;
    int tokens = 0;
    gboolean in_ascii_word = FALSE;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p < 0x80) {
            if (g_ascii_isalnum(*p)) {
                if (!in_ascii_word) tokens++;
                in_ascii_word = TRUE;
            } else {
                in_ascii_word = FALSE;
            }
        } else {
            in_ascii_word = FALSE;
            tokens++;
        }
    }
    return tokens;
}

static void on_history_message_tokens(int id, const char *role, const char *content, gpointer user_data) {
    (void)id;
    (void)role;
    int *tokens = (int *)user_data;
    *tokens += estimate_tokens_from_text(content);
}

static void update_context_length_label(int total_tokens) {
    if (!context_label) return;
    if (total_tokens < 0) total_tokens = 0;
    char *text = g_strdup_printf("%d tokens", total_tokens);
    gtk_label_set_text(GTK_LABEL(context_label), text);
    g_free(text);
}

static void update_context_length_for_session(int session_id) {
    int tokens = 0;
    if (current_db && session_id > 0) {
        db_get_messages(current_db, session_id, on_history_message_tokens, &tokens);
    }
    if (context_label) {
        GtkWidget *context_bar = gtk_widget_get_parent(context_label);
        GtkWidget *title_bar = context_bar ? gtk_widget_get_parent(context_bar) : NULL;
        gboolean has_session = current_db && session_id > 0;
        if (context_bar) gtk_widget_set_visible(context_bar, has_session);
        if (title_bar) gtk_widget_set_visible(title_bar, has_session);
        if (has_session) update_context_length_label(tokens);
    }
}

static char *session_name_by_id(int session_id) {
    if (!current_store || session_id <= 0) return NULL;
    guint n = g_list_model_get_n_items(G_LIST_MODEL(current_store));
    char *name = NULL;
    for (guint i = 0; i < n; i++) {
        ChatSession *s = g_list_model_get_item(G_LIST_MODEL(current_store), i);
        if (chat_session_get_id(s) == session_id) {
            name = g_strdup(chat_session_get_name(s));
            g_object_unref(s);
            break;
        }
        g_object_unref(s);
    }
    return name;
}

static void update_session_title(int session_id, const char *title) {
    if (!current_db || !current_store || session_id <= 0 || !title || !*title) return;
    if (session_id == current_session_id) update_chat_title_label(title);
    db_update_session_name_by_id(current_db, session_id, title);
    guint n = g_list_model_get_n_items(G_LIST_MODEL(current_store));
    for (guint i = 0; i < n; i++) {
        ChatSession *s = g_list_model_get_item(G_LIST_MODEL(current_store), i);
        if (chat_session_get_id(s) == session_id) {
            chat_session_set_name(s, title);
            g_object_unref(s);
            break;
        }
        g_object_unref(s);
    }
}

static void on_search_toggled(GtkButton *btn, gpointer user_data) {
    (void)user_data;
    search_enabled = !search_enabled;
    if (search_enabled) {
        gtk_widget_add_css_class(GTK_WIDGET(btn), "search-active");
    } else {
        gtk_widget_remove_css_class(GTK_WIDGET(btn), "search-active");
    }
}

typedef struct {
    int index;
    char *id;
    char *name;
    GString *arguments;
} ToolCall;

static void tool_call_free(gpointer data) {
    ToolCall *call = (ToolCall *)data;
    if (!call) return;
    g_free(call->id);
    g_free(call->name);
    if (call->arguments) g_string_free(call->arguments, TRUE);
    g_free(call);
}

static ToolCall *find_or_add_tool_call(GPtrArray *calls, int index) {
    for (guint i = 0; i < calls->len; i++) {
        ToolCall *call = g_ptr_array_index(calls, i);
        if (call->index == index) return call;
    }
    ToolCall *call = g_new0(ToolCall, 1);
    call->index = index;
    call->arguments = g_string_new(NULL);
    g_ptr_array_add(calls, call);
    return call;
}

static const char *json_object_get_string_value(JsonObject *obj, const char *key) {
    if (!obj || !json_object_has_member(obj, key)) return NULL;
    JsonNode *node = json_object_get_member(obj, key);
    if (!node || !JSON_NODE_HOLDS_VALUE(node)) return NULL;
    if (json_node_get_value_type(node) != G_TYPE_STRING) return NULL;
    return json_node_get_string(node);
}

static char *build_chat_request_body(const char *sys_prompt, const char *fallback_text,
                                     gboolean include_title, gboolean enable_search,
                                     GPtrArray *extra_messages) {
    JsonBuilder *jb = json_builder_new();
    json_builder_begin_object(jb);
    json_builder_set_member_name(jb, "model");
    json_builder_add_string_value(jb, "deepseek-flash");
    json_builder_set_member_name(jb, "stream");
    json_builder_add_boolean_value(jb, TRUE);

    if (include_title) {
        json_builder_set_member_name(jb, "title");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "enabled");
        json_builder_add_boolean_value(jb, TRUE);
        json_builder_end_object(jb);
    }

    json_builder_set_member_name(jb, "messages");
    json_builder_begin_array(jb);

    if (sys_prompt && *sys_prompt) {
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "role");
        json_builder_add_string_value(jb, "system");
        json_builder_set_member_name(jb, "content");
        json_builder_add_string_value(jb, sys_prompt);
        json_builder_end_object(jb);
    }

    if (current_session_id > 0 && current_db) {
        db_get_messages(current_db, current_session_id, on_history_message, jb);
    } else if (fallback_text) {
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "role");
        json_builder_add_string_value(jb, "user");
        json_builder_set_member_name(jb, "content");
        json_builder_add_string_value(jb, fallback_text);
        json_builder_end_object(jb);
    }

    if (extra_messages) {
        for (guint i = 0; i < extra_messages->len; i++) {
            JsonNode *node = g_ptr_array_index(extra_messages, i);
            json_builder_add_value(jb, json_node_copy(node));
        }
    }
    json_builder_end_array(jb);

    if (enable_search) {
        json_builder_set_member_name(jb, "tools");
        json_builder_begin_array(jb);
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "type");
        json_builder_add_string_value(jb, "function");
        json_builder_set_member_name(jb, "function");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "name");
        json_builder_add_string_value(jb, "search");
        json_builder_set_member_name(jb, "description");
        json_builder_add_string_value(jb, "Search the web for up-to-date information");
        json_builder_set_member_name(jb, "parameters");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "type");
        json_builder_add_string_value(jb, "object");
        json_builder_set_member_name(jb, "properties");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "query");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "type");
        json_builder_add_string_value(jb, "string");
        json_builder_end_object(jb);
        json_builder_end_object(jb);
        json_builder_set_member_name(jb, "required");
        json_builder_begin_array(jb);
        json_builder_add_string_value(jb, "query");
        json_builder_end_array(jb);
        json_builder_end_object(jb);
        json_builder_end_object(jb);
        json_builder_end_object(jb);
        json_builder_end_array(jb);
    }

    json_builder_end_object(jb);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(jb);
    json_generator_set_root(gen, root);
    char *body = json_generator_to_data(gen, NULL);
    json_node_free(root);
    g_object_unref(gen);
    g_object_unref(jb);
    return body;
}

static void pump_ui_events(void) {
    while (g_main_context_iteration(NULL, FALSE)) {}
}

static GtkWidget *stream_chat_response(GInputStream *stream, GString *content, GPtrArray *tool_calls) {
    GtkWidget *reply_view = NULL;
    gint64 last_render_time = 0;
    JsonParser *parser = json_parser_new();
    GDataInputStream *data_stream = g_data_input_stream_new(stream);
    char *line = NULL;
    while ((line = g_data_input_stream_read_line(data_stream, NULL, NULL, NULL)) != NULL) {
        if (g_str_has_prefix(line, "data: ")) {
            const char *payload = line + 6;
            if (g_strcmp0(payload, "[DONE]") == 0) {
                g_free(line);
                break;
            }
            if (json_parser_load_from_data(parser, payload, -1, NULL)) {
                JsonNode *r = json_parser_get_root(parser);
                if (JSON_NODE_HOLDS_OBJECT(r)) {
                    JsonObject *obj = json_node_get_object(r);
                    if (json_object_has_member(obj, "choices")) {
                        JsonArray *choices = json_object_get_array_member(obj, "choices");
                        if (json_array_get_length(choices) > 0) {
                            JsonObject *ch = json_array_get_object_element(choices, 0);
                            if (json_object_has_member(ch, "delta")) {
                                JsonObject *delta = json_object_get_object_member(ch, "delta");
                                if (json_object_has_member(delta, "content")) {
                                    const char *piece = json_object_get_string_value(delta, "content");
                                    if (piece) {
                                        g_string_append(content, piece);
                                        if (!reply_view) reply_view = append_message("assistant", "");
                                        gint64 now = g_get_monotonic_time();
                                        if (reply_view && (now - last_render_time >= 80000)) {
                                            markdown_view_set_markdown(reply_view, content->str);
                                            scroll_to_bottom();
                                            pump_ui_events();
                                            last_render_time = now;
                                        }
                                    }
                                }
                                if (json_object_has_member(delta, "title")) {
                                    const char *title = json_object_get_string_value(delta, "title");
                                    if (title && *title && current_session_id > 0) {
                                        update_session_title(current_session_id, title);
                                    }
                                }
                                if (json_object_has_member(delta, "tool_calls")) {
                                    JsonArray *calls = json_object_get_array_member(delta, "tool_calls");
                                    guint n_calls = json_array_get_length(calls);
                                    for (guint i = 0; i < n_calls; i++) {
                                        JsonObject *call_obj = json_array_get_object_element(calls, i);
                                        int idx = 0;
                                        if (json_object_has_member(call_obj, "index")) {
                                            idx = (int)json_object_get_int_member(call_obj, "index");
                                        }
                                        ToolCall *call = find_or_add_tool_call(tool_calls, idx);
                                        const char *id = json_object_get_string_value(call_obj, "id");
                                        if (id && *id) {
                                            g_free(call->id);
                                            call->id = g_strdup(id);
                                        }
                                        if (json_object_has_member(call_obj, "function")) {
                                            JsonNode *fn_node = json_object_get_member(call_obj, "function");
                                            if (fn_node && JSON_NODE_HOLDS_OBJECT(fn_node)) {
                                                JsonObject *fn = json_node_get_object(fn_node);
                                                const char *name = json_object_get_string_value(fn, "name");
                                                if (name && *name) {
                                                    g_free(call->name);
                                                    call->name = g_strdup(name);
                                                }
                                                const char *args = json_object_get_string_value(fn, "arguments");
                                                if (args) g_string_append(call->arguments, args);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        g_free(line);
    }
    if (reply_view) {
        markdown_view_set_markdown(reply_view, content->str);
        scroll_to_bottom();
        pump_ui_events();
    }
    g_object_unref(parser);
    g_object_unref(data_stream);
    return reply_view;
}

static void handle_http_error_stream(GInputStream *stream, guint status) {
    char *detail = NULL;
    if (status != 400) {
        GByteArray *response = g_byte_array_new();
        guint8 chunk[4096];
        gssize n;
        while ((n = g_input_stream_read(stream, chunk, sizeof(chunk), NULL, NULL)) > 0) {
            g_byte_array_append(response, chunk, (guint)n);
        }
        char *response_body = g_strndup((const char *)response->data, response->len);
        detail = parse_api_error_message(response_body);
        g_free(response_body);
        g_byte_array_free(response, TRUE);
    }

    char *message = http_error_message_for_status(status);
    char *display = NULL;
    if (status != 400 && detail && *detail) {
        display = g_strdup_printf("%s\n\n%s", message, detail);
    } else {
        display = g_strdup(message);
    }
    /* HTTP errors, especially raw server details for 400, are never persisted. */
    append_http_error_message(display, status);
    g_free(display);
    g_free(message);
    g_free(detail);
}

static char *extract_tool_query(const char *arguments) {
    char *query = NULL;
    if (arguments && *arguments) {
        JsonParser *parser = json_parser_new();
        if (json_parser_load_from_data(parser, arguments, -1, NULL)) {
            JsonNode *root = json_parser_get_root(parser);
            if (root && JSON_NODE_HOLDS_OBJECT(root)) {
                const char *q = json_object_get_string_value(json_node_get_object(root), "query");
                if (q && *q) query = g_strdup(q);
            }
        }
        g_object_unref(parser);
    }
    if (!query) query = g_strdup(arguments ? arguments : "");
    return query;
}

static char *deepseek_search_query(const char *api_key, const char *query) {
    if (!query || !*query) return g_strdup("Search query is empty.");

    SoupSession *session = soup_session_new();
    SoupMessage *msg = soup_message_new("POST", "https://api.deepseek.com/v1/tools/search");
    if (!msg) {
        g_object_unref(session);
        return g_strdup("Failed to create search request.");
    }

    char *auth = g_strdup_printf("Bearer %s", api_key);
    soup_message_headers_replace(soup_message_get_request_headers(msg), "Authorization", auth);
    g_free(auth);
    soup_message_headers_replace(soup_message_get_request_headers(msg), "Content-Type", "application/json");

    JsonBuilder *jb = json_builder_new();
    json_builder_begin_object(jb);
    json_builder_set_member_name(jb, "query");
    json_builder_add_string_value(jb, query);
    json_builder_set_member_name(jb, "count");
    json_builder_add_int_value(jb, 5);
    json_builder_end_object(jb);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(jb);
    json_generator_set_root(gen, root);
    char *body = json_generator_to_data(gen, NULL);
    GBytes *req_bytes = g_bytes_new(body, strlen(body));
    soup_message_set_request_body_from_bytes(msg, "application/json", req_bytes);
    g_bytes_unref(req_bytes);

    GError *error = NULL;
    GBytes *resp = soup_session_send_and_read(session, msg, NULL, &error);
    char *result = NULL;

    if (error || !resp) {
        result = g_strdup_printf("Search request failed: %s", error ? error->message : "unknown error");
    } else {
        guint status = soup_message_get_status(msg);
        gsize len = 0;
        const char *data = g_bytes_get_data(resp, &len);
        char *response_body = g_strndup(data ? data : "", len);
        if (status < 200 || status >= 300) {
            char *detail = parse_api_error_message(response_body);
            result = g_strdup_printf("Search failed (HTTP %u)%s%s",
                                     status,
                                     detail && *detail ? ": " : "",
                                     detail && *detail ? detail : "");
            g_free(detail);
        } else {
            JsonParser *parser = json_parser_new();
            GString *out = g_string_new(NULL);
            if (json_parser_load_from_data(parser, response_body, -1, NULL)) {
                JsonNode *r = json_parser_get_root(parser);
                if (r && JSON_NODE_HOLDS_OBJECT(r)) {
                    JsonObject *obj = json_node_get_object(r);
                    if (json_object_has_member(obj, "results")) {
                        JsonArray *results = json_object_get_array_member(obj, "results");
                        guint n = json_array_get_length(results);
                        for (guint i = 0; i < n; i++) {
                            JsonObject *item = json_array_get_object_element(results, i);
                            const char *title = json_object_get_string_value(item, "title");
                            const char *url = json_object_get_string_value(item, "url");
                            const char *snippet = json_object_get_string_value(item, "snippet");
                            const char *summary = json_object_get_string_value(item, "summary");
                            const char *site_name = json_object_get_string_value(item, "site_name");
                            const char *date = json_object_get_string_value(item, "date");
                            g_string_append_printf(out, "%u. %s\n", i + 1, title ? title : "Untitled");
                            if (url && *url) g_string_append_printf(out, "URL: %s\n", url);
                            if (site_name && *site_name) g_string_append_printf(out, "Site: %s\n", site_name);
                            if (date && *date) g_string_append_printf(out, "Date: %s\n", date);
                            if (snippet && *snippet) g_string_append_printf(out, "Snippet: %s\n", snippet);
                            if (summary && *summary) g_string_append_printf(out, "Summary: %s\n", summary);
                            g_string_append_c(out, '\n');
                        }
                    }
                }
            }
            g_object_unref(parser);
            if (out->len == 0) g_string_append(out, "No search results found.");
            result = g_string_free(out, FALSE);
        }
        g_free(response_body);
    }

    if (resp) g_bytes_unref(resp);
    if (error) g_error_free(error);
    g_free(body);
    json_node_free(root);
    g_object_unref(gen);
    g_object_unref(jb);
    g_object_unref(msg);
    g_object_unref(session);
    return result;
}

static JsonNode *build_assistant_tool_message(const char *content, GPtrArray *tool_calls) {
    JsonBuilder *jb = json_builder_new();
    json_builder_begin_object(jb);
    json_builder_set_member_name(jb, "role");
    json_builder_add_string_value(jb, "assistant");
    json_builder_set_member_name(jb, "content");
    json_builder_add_string_value(jb, content ? content : "");
    json_builder_set_member_name(jb, "tool_calls");
    json_builder_begin_array(jb);
    for (guint i = 0; i < tool_calls->len; i++) {
        ToolCall *call = g_ptr_array_index(tool_calls, i);
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "id");
        json_builder_add_string_value(jb, call->id ? call->id : "");
        json_builder_set_member_name(jb, "type");
        json_builder_add_string_value(jb, "function");
        json_builder_set_member_name(jb, "function");
        json_builder_begin_object(jb);
        json_builder_set_member_name(jb, "name");
        json_builder_add_string_value(jb, call->name ? call->name : "");
        json_builder_set_member_name(jb, "arguments");
        json_builder_add_string_value(jb, call->arguments ? call->arguments->str : "");
        json_builder_end_object(jb);
        json_builder_end_object(jb);
    }
    json_builder_end_array(jb);
    json_builder_end_object(jb);
    JsonNode *node = json_builder_get_root(jb);
    g_object_unref(jb);
    return node;
}

static JsonNode *build_tool_result_message(const char *tool_call_id, const char *content) {
    JsonBuilder *jb = json_builder_new();
    json_builder_begin_object(jb);
    json_builder_set_member_name(jb, "role");
    json_builder_add_string_value(jb, "tool");
    json_builder_set_member_name(jb, "tool_call_id");
    json_builder_add_string_value(jb, tool_call_id ? tool_call_id : "");
    json_builder_set_member_name(jb, "content");
    json_builder_add_string_value(jb, content ? content : "");
    json_builder_end_object(jb);
    JsonNode *node = json_builder_get_root(jb);
    g_object_unref(jb);
    return node;
}

static void generate_assistant_reply(const char *api_key, const char *sys_prompt,
                                     const char *fallback_text, gboolean include_title_first) {
    SoupSession *soup = soup_session_new();
    GPtrArray *extra_messages = g_ptr_array_new_with_free_func((GDestroyNotify)json_node_free);

    for (int round = 0; round < 5; round++) {
        gboolean include_title = (round == 0 && include_title_first);
        char *body = build_chat_request_body(sys_prompt, fallback_text, include_title, search_enabled, extra_messages);

        SoupMessage *msg = soup_message_new("POST", "https://api.deepseek.com/chat/completions");
        if (!msg) {
            append_message("assistant", i18n_get("api_invalid"));
            g_free(body);
            break;
        }

        char *auth = g_strdup_printf("Bearer %s", api_key);
        soup_message_headers_replace(soup_message_get_request_headers(msg), "Authorization", auth);
        g_free(auth);
        soup_message_headers_replace(soup_message_get_request_headers(msg), "Content-Type", "application/json");
        GBytes *req_bytes = g_bytes_new(body, strlen(body));
        soup_message_set_request_body_from_bytes(msg, "application/json", req_bytes);
        g_bytes_unref(req_bytes);

        GError *error = NULL;
        GInputStream *stream = soup_session_send(soup, msg, NULL, &error);
        if (error || !stream) {
            append_message("assistant", error ? error->message : "Request failed");
            if (error) g_error_free(error);
            g_free(body);
            g_object_unref(msg);
            break;
        }

        guint status = soup_message_get_status(msg);
        if (status < 200 || status >= 300) {
            handle_http_error_stream(stream, status);
            g_object_unref(stream);
            g_free(body);
            g_object_unref(msg);
            break;
        }

        GString *content = g_string_new(NULL);
        GPtrArray *tool_calls = g_ptr_array_new_with_free_func(tool_call_free);
        GtkWidget *reply_view = stream_chat_response(stream, content, tool_calls);
        g_object_unref(stream);

        if (tool_calls->len == 0 || round == 4) {
            if (content->len > 0 && current_session_id > 0 && current_db) {
                int msg_id = db_insert_message(current_db, current_session_id, "assistant", content->str);
                if (reply_view) add_message_actions(reply_view, msg_id, content->str, TRUE);
            }
            g_string_free(content, TRUE);
            g_ptr_array_free(tool_calls, TRUE);
            g_free(body);
            g_object_unref(msg);
            break;
        }

        JsonNode *assistant_msg = build_assistant_tool_message(content->str, tool_calls);
        g_ptr_array_add(extra_messages, assistant_msg);

        for (guint i = 0; i < tool_calls->len; i++) {
            ToolCall *call = g_ptr_array_index(tool_calls, i);
            char *result = NULL;
            if (call->name && g_strcmp0(call->name, "search") == 0) {
                char *query = extract_tool_query(call->arguments ? call->arguments->str : NULL);
                result = deepseek_search_query(api_key, query);
                g_free(query);
            } else {
                result = g_strdup("Unknown tool.");
            }
            JsonNode *tool_msg = build_tool_result_message(call->id, result);
            g_ptr_array_add(extra_messages, tool_msg);
            g_free(result);
        }

        g_string_free(content, TRUE);
        g_ptr_array_free(tool_calls, TRUE);
        g_free(body);
        g_object_unref(msg);
    }

    g_ptr_array_free(extra_messages, TRUE);
    g_object_unref(soup);
}

typedef struct {
    GtkWidget *item;
    int message_id;
} RegenerateCtx;

static gboolean regenerate_idle(gpointer data) {
    RegenerateCtx *ctx = (RegenerateCtx *)data;
    if (current_db && current_session_id > 0 && ctx->message_id > 0) {
        db_delete_messages_from_id(current_db, current_session_id, ctx->message_id);
    }

    if (msg_box && ctx->item) {
        GtkWidget *child = ctx->item;
        while (child) {
            GtkWidget *next = gtk_widget_get_next_sibling(child);
            gtk_box_remove(GTK_BOX(msg_box), child);
            child = next;
        }
    }
    if (ctx->item) g_object_unref(ctx->item);
    g_free(ctx);

    char *api_key = read_api_key();
    if (!api_key || !*api_key) {
        append_message("assistant", i18n_get("api_empty"));
        g_free(api_key);
        return G_SOURCE_REMOVE;
    }
    char *sys_prompt = read_system_prompt();
    generate_assistant_reply(api_key, sys_prompt, NULL, FALSE);
    g_free(api_key);
    g_free(sys_prompt);
    return G_SOURCE_REMOVE;
}

static void on_regenerate_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *item = GTK_WIDGET(user_data);
    if (!item) return;
    int message_id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "message-id"));
    if (message_id <= 0) return;
    RegenerateCtx *ctx = g_new0(RegenerateCtx, 1);
    ctx->item = g_object_ref(item);
    ctx->message_id = message_id;
    g_idle_add(regenerate_idle, ctx);
}

static void on_send_clicked(GtkWidget *button, gpointer user_data) {
    (void)button;
    GtkTextBuffer *buffer = GTK_TEXT_BUFFER(user_data);
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    if (!text || !*text) {
        g_free(text);
        return;
    }

    if (!session_is_visible(current_session_id) && current_sidebar) {
        ChatSession *session = sidebar_create_new_session(current_sidebar);
        if (session) {
            int new_id = chat_session_get_id(session);
            g_object_unref(session);
            if (new_id > 0) chat_view_load_session(new_id);
        }
    }

    gboolean first_msg = is_first_message(current_session_id);

    auto_scroll = TRUE;
    GtkWidget *user_body = append_message("user", text);
    add_message_actions(user_body, 0, text, FALSE);
    if (current_session_id > 0 && current_db) {
        db_insert_message(current_db, current_session_id, "user", text);
        update_context_length_for_session(current_session_id);
    }
    gtk_text_buffer_set_text(buffer, "", -1);
    pump_ui_events();
    scroll_to_bottom_animated();

    char *api_key = read_api_key();
    if (!api_key || !*api_key) {
        append_message("assistant", i18n_get("api_empty"));
        g_free(api_key);
        g_free(text);
        return;
    }

    char *sys_prompt = read_system_prompt();
    generate_assistant_reply(api_key, sys_prompt, text, first_msg);
    g_free(api_key);
    g_free(sys_prompt);
    g_free(text);
}

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data) {
    (void)controller; (void)keycode;
    GtkTextView *view = GTK_TEXT_VIEW(user_data);
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (state & GDK_SHIFT_MASK) {
            return FALSE;
        }
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
        on_send_clicked(NULL, buffer);
        return TRUE;
    }
    return FALSE;
}

GtkWidget *chat_view_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(box, TRUE);
    gtk_widget_add_css_class(box, "content");

    GtkWidget *scrolled = gtk_scrolled_window_new();
    msg_scrolled = scrolled;
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled));
    g_signal_connect(vadj, "value-changed", G_CALLBACK(on_msg_adjustment_value_changed), NULL);
    g_signal_connect(vadj, "changed", G_CALLBACK(on_msg_adjustment_changed), NULL);
    gtk_widget_add_tick_callback(scrolled, on_scroll_tick, NULL, NULL);

    msg_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(msg_box, 16);
    gtk_widget_set_margin_bottom(msg_box, 16);
    gtk_widget_set_margin_start(msg_box, 18);
    gtk_widget_set_margin_end(msg_box, 18);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), msg_box);

    GtkWidget *title_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(title_bar, "chat-title-bar");
    gtk_widget_set_hexpand(title_bar, TRUE);
    title_label = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(title_label), 60);
    gtk_widget_add_css_class(title_label, "chat-title");
    gtk_box_append(GTK_BOX(title_bar), title_label);
    GtkWidget *title_spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(title_spacer, TRUE);
    gtk_box_append(GTK_BOX(title_bar), title_spacer);
    GtkWidget *context_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(context_bar, "context-length-bar");
    gtk_widget_set_halign(context_bar, GTK_ALIGN_END);
    context_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(context_label), 1.0f);
    gtk_widget_add_css_class(context_label, "context-length");
    gtk_box_append(GTK_BOX(context_bar), context_label);
    gtk_widget_set_visible(context_bar, FALSE);
    gtk_box_append(GTK_BOX(title_bar), context_bar);
    g_object_set_data(G_OBJECT(title_bar), "context-bar", context_bar);
    gtk_widget_set_visible(title_bar, FALSE);

    GtkWidget *input_area = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(input_area, 8);
    gtk_widget_set_margin_bottom(input_area, 14);
    gtk_widget_set_margin_start(input_area, 18);
    gtk_widget_set_margin_end(input_area, 18);

    GtkWidget *input_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_hexpand(input_card, TRUE);
    gtk_widget_add_css_class(input_card, "chat-input-card");

    input_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(input_view), GTK_WRAP_WORD_CHAR);
    gtk_widget_set_hexpand(input_view, TRUE);
    gtk_widget_add_css_class(input_view, "chat-entry");
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(input_view), FALSE);

    input_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(input_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(input_scroll), input_view);
    gtk_widget_set_hexpand(input_scroll, TRUE);
    gtk_widget_set_size_request(input_scroll, -1, 44);

    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(input_view));
    text_redraw_connect_text_view(input_view);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_key_pressed), input_view);
    gtk_widget_add_controller(input_view, key_ctrl);

    GtkWidget *bottom_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_hexpand(bottom_row, TRUE);

    search_btn = gtk_button_new_with_label(i18n_get("chat_search"));
    if (search_enabled) gtk_widget_add_css_class(search_btn, "search-active");
    gtk_widget_add_css_class(search_btn, "search-btn");
    gtk_widget_add_css_class(search_btn, "flat");
    gtk_widget_set_halign(search_btn, GTK_ALIGN_START);
    g_signal_connect(search_btn, "clicked", G_CALLBACK(on_search_toggled), NULL);

    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);

    GtkWidget *send_btn = gtk_button_new_with_label("↑");
    gtk_widget_add_css_class(send_btn, "send-btn");
    gtk_widget_add_css_class(send_btn, "flat");
    gtk_widget_set_halign(send_btn, GTK_ALIGN_END);
    g_signal_connect(send_btn, "clicked", G_CALLBACK(on_send_clicked), buffer);

    gtk_box_append(GTK_BOX(bottom_row), search_btn);
    gtk_box_append(GTK_BOX(bottom_row), spacer);
    gtk_box_append(GTK_BOX(bottom_row), send_btn);

    gtk_box_append(GTK_BOX(input_card), input_scroll);
    gtk_box_append(GTK_BOX(input_card), bottom_row);

    gtk_box_append(GTK_BOX(input_area), input_card);

    gtk_box_append(GTK_BOX(box), title_bar);
    gtk_box_append(GTK_BOX(box), scrolled);
    gtk_box_append(GTK_BOX(box), input_area);

    return box;
}