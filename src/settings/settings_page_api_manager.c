#include "settings/settings_page.h"
#include "i18n.h"
#include "text_redraw.h"
#include <json-glib/json-glib.h>
#include <glib/gstdio.h>
#include <libsoup/soup.h>
#include <string.h>

static GtkWidget *input_entry = NULL;
static GtkWidget *confirm_btn = NULL;
static GtkWidget *status_label = NULL;
static gboolean api_verified = FALSE;

static char *load_saved_api_key(void) {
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

static void save_api_key(const char *key) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "api.json", NULL);

    JsonBuilder *builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "api_key");
    json_builder_add_string_value(builder, key ? key : "");
    json_builder_set_member_name(builder, "base_url");
    json_builder_add_string_value(builder, "https://api.deepseek.com");
    json_builder_set_member_name(builder, "model");
    json_builder_add_string_value(builder, "deepseek-flash");
    json_builder_end_object(builder);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(builder);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);
    json_generator_set_indent(gen, 4);

    GError *error = NULL;
    if (!json_generator_to_file(gen, path, &error)) {
        if (error) g_error_free(error);
    }

    json_node_free(root);
    g_object_unref(gen);
    g_object_unref(builder);
    g_free(path);
    g_free(app_dir);
}

static gboolean test_api_key(const char *key, char **error_out) {
    if (!key || !*key) {
        if (error_out) *error_out = g_strdup(i18n_get("api_empty"));
        return FALSE;
    }

    SoupSession *session = soup_session_new();
    SoupMessage *msg = soup_message_new("POST", "https://api.deepseek.com/chat/completions");
    if (!msg) {
        if (error_out) *error_out = g_strdup(i18n_get("api_invalid"));
        g_object_unref(session);
        return FALSE;
    }

    char *auth = g_strdup_printf("Bearer %s", key);
    soup_message_headers_replace(soup_message_get_request_headers(msg), "Authorization", auth);
    g_free(auth);
    soup_message_headers_replace(soup_message_get_request_headers(msg), "Content-Type", "application/json");

    const char *body = "{\"model\":\"deepseek-flash\",\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}],\"max_tokens\":16}";
    GBytes *req_bytes = g_bytes_new(body, strlen(body));
    soup_message_set_request_body_from_bytes(msg, "application/json", req_bytes);
    g_bytes_unref(req_bytes);

    GError *error = NULL;
    GBytes *resp = soup_session_send_and_read(session, msg, NULL, &error);
    gboolean ok = FALSE;

    if (error) {
        if (error_out) *error_out = g_strdup(error->message);
        g_error_free(error);
    } else {
        gsize len = 0;
        const char *data = g_bytes_get_data(resp, &len);
        guint status = soup_message_get_status(msg);
        if (status >= 200 && status < 300) {
            ok = TRUE;
            if (error_out) *error_out = NULL;
        } else {
            if (error_out) {
                *error_out = g_strdup_printf("HTTP %u: %.*s", status, (int)(len > 200 ? 200 : len), data ? data : "");
            }
        }
    }

    if (resp) g_bytes_unref(resp);
    g_object_unref(msg);
    g_object_unref(session);
    return ok;
}

static void update_confirm_btn_text(void) {
    if (api_verified) {
        gtk_button_set_label(GTK_BUTTON(confirm_btn), "✎");
    } else {
        gtk_button_set_label(GTK_BUTTON(confirm_btn), i18n_get("confirm"));
    }
}

static void on_entry_changed(GtkEditable *editable, gpointer user_data) {
    (void)editable; (void)user_data;
    if (api_verified) {
        api_verified = FALSE;
        update_confirm_btn_text();
    }
}

static void on_confirm_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    const char *key = gtk_editable_get_text(GTK_EDITABLE(input_entry));
    char *err = NULL;

    if (!key || !*key) {
        gtk_label_set_text(GTK_LABEL(status_label), i18n_get("api_empty"));
        return;
    }

    gtk_label_set_text(GTK_LABEL(status_label), i18n_get("api_verifying"));
    while (g_main_context_iteration(NULL, FALSE)) {}

    if (test_api_key(key, &err)) {
        save_api_key(key);
        api_verified = TRUE;
        gtk_label_set_text(GTK_LABEL(status_label), i18n_get("api_valid"));
    } else {
        api_verified = FALSE;
        gtk_label_set_text(GTK_LABEL(status_label), err ? err : i18n_get("api_invalid"));
    }
    g_free(err);
    update_confirm_btn_text();
}

GtkWidget *settings_page_api_manager_new(void) {
    api_verified = FALSE;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *title = gtk_label_new(i18n_get("api_input_title"));
    gtk_widget_add_css_class(title, "settings-page-title");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), title);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_hexpand(card, TRUE);
    gtk_widget_add_css_class(card, "api-input-card");

    input_entry = gtk_entry_new();
    text_redraw_connect_editable(input_entry);
    gtk_entry_set_visibility(GTK_ENTRY(input_entry), FALSE);
    gtk_widget_set_hexpand(input_entry, TRUE);
    gtk_widget_add_css_class(input_entry, "api-input-entry");
    g_signal_connect(input_entry, "changed", G_CALLBACK(on_entry_changed), NULL);
    gtk_box_append(GTK_BOX(card), input_entry);

    confirm_btn = gtk_button_new_with_label(i18n_get("confirm"));
    gtk_widget_add_css_class(confirm_btn, "api-confirm-btn");
    gtk_widget_add_css_class(confirm_btn, "flat");
    g_signal_connect(confirm_btn, "clicked", G_CALLBACK(on_confirm_clicked), NULL);
    gtk_box_append(GTK_BOX(card), confirm_btn);

    gtk_box_append(GTK_BOX(box), card);

    status_label = gtk_label_new("");
    gtk_widget_set_halign(status_label, GTK_ALIGN_START);
    gtk_label_set_wrap(GTK_LABEL(status_label), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(status_label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(status_label), 80);
    gtk_label_set_xalign(GTK_LABEL(status_label), 0.0);
    gtk_widget_add_css_class(status_label, "api-status-label");
    gtk_box_append(GTK_BOX(box), status_label);

    char *saved_key = load_saved_api_key();
    if (saved_key && *saved_key) {
        gtk_editable_set_text(GTK_EDITABLE(input_entry), saved_key);
    }
    g_free(saved_key);

    update_confirm_btn_text();

    return box;
}