#include "settings/settings_page.h"
#include "i18n.h"
#include "text_redraw.h"
#include <json-glib/json-glib.h>
#include <glib/gstdio.h>

static void save_font_to_json(const char *family, int size) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "font.json", NULL);

    JsonBuilder *builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "fonts");
    json_builder_begin_array(builder);
    json_builder_add_string_value(builder, family ? family : "Sans");
    json_builder_add_string_value(builder, "Noto Sans CJK SC");
    json_builder_end_array(builder);
    json_builder_set_member_name(builder, "size");
    json_builder_add_int_value(builder, size > 0 ? size : 12);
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

static PangoFontDescription *load_font_from_json(void) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    char *path = g_build_filename(app_dir, "font.json", NULL);

    PangoFontDescription *desc = NULL;

    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        JsonParser *parser = json_parser_new();
        GError *error = NULL;
        if (json_parser_load_from_file(parser, path, &error)) {
            JsonNode *root = json_parser_get_root(parser);
            if (JSON_NODE_HOLDS_OBJECT(root)) {
                JsonObject *obj = json_node_get_object(root);
                const char *font = "Sans";
                int size = 12;

                if (json_object_has_member(obj, "fonts")) {
                    JsonArray *arr = json_object_get_array_member(obj, "fonts");
                    if (json_array_get_length(arr) > 0) {
                        font = json_array_get_string_element(arr, 0);
                    }
                }
                if (json_object_has_member(obj, "size")) {
                    size = (int)json_object_get_int_member(obj, "size");
                }

                desc = pango_font_description_new();
                pango_font_description_set_family(desc, font);
                pango_font_description_set_size(desc, size * PANGO_SCALE);
            }
        }
        if (error) g_error_free(error);
        g_object_unref(parser);
    }

    g_free(path);
    g_free(app_dir);
    return desc;
}

static void on_font_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    (void)user_data;
    GtkFontDialogButton *btn = GTK_FONT_DIALOG_BUTTON(obj);
    PangoFontDescription *desc = gtk_font_dialog_button_get_font_desc(btn);
    if (desc) {
        const char *family = pango_font_description_get_family(desc);
        int size = pango_font_description_get_size(desc) / PANGO_SCALE;
        if (size <= 0) size = 12;

        i18n_apply_font(family ? family : "Sans", size);

        save_font_to_json(family ? family : "Sans", size);
    }
}

static void save_system_prompt(const char *text) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "system_prompt.txt", NULL);

    GError *error = NULL;
    if (!g_file_set_contents(path, text ? text : "", -1, &error)) {
        if (error) g_error_free(error);
    }
    g_free(path);
    g_free(app_dir);
}

static char *load_system_prompt(void) {
    const char *config_dir = g_get_user_config_dir();
    char *path = g_build_filename(config_dir, "chatapi", "system_prompt.txt", NULL);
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

static void on_prompt_changed(GtkTextBuffer *buffer, gpointer user_data) {
    (void)user_data;
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    save_system_prompt(text ? text : "");
    g_free(text);
}

static void on_code_line_numbers_toggled(GtkCheckButton *btn, gpointer user_data) {
    (void)user_data;
    i18n_set_code_line_numbers(gtk_check_button_get_active(btn));
}

GtkWidget *settings_page_general_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *label = gtk_label_new(i18n_get("settings_general"));
    gtk_widget_add_css_class(label, "settings-page-title");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *font_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *font_label = gtk_label_new(i18n_get("font"));
    gtk_widget_set_hexpand(font_label, TRUE);
    gtk_widget_set_halign(font_label, GTK_ALIGN_START);

    GtkFontDialog *dialog = gtk_font_dialog_new();
    g_object_set(dialog, "title", i18n_get("font_button"), NULL);

    GtkWidget *font_btn = gtk_font_dialog_button_new(dialog);
    gtk_font_dialog_button_set_use_font(GTK_FONT_DIALOG_BUTTON(font_btn), TRUE);
    gtk_font_dialog_button_set_use_size(GTK_FONT_DIALOG_BUTTON(font_btn), TRUE);

    PangoFontDescription *saved_desc = load_font_from_json();
    if (saved_desc) {
        gtk_font_dialog_button_set_font_desc(GTK_FONT_DIALOG_BUTTON(font_btn), saved_desc);
        pango_font_description_free(saved_desc);
    }

    g_signal_connect(font_btn, "notify::font-desc", G_CALLBACK(on_font_changed), NULL);

    gtk_box_append(GTK_BOX(font_row), font_label);
    gtk_box_append(GTK_BOX(font_row), font_btn);
    gtk_box_append(GTK_BOX(box), font_row);

    GtkWidget *line_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *line_label = gtk_label_new(i18n_get("code_line_numbers"));
    gtk_widget_set_hexpand(line_label, TRUE);
    gtk_widget_set_halign(line_label, GTK_ALIGN_START);
    GtkWidget *line_check = gtk_check_button_new();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(line_check), i18n_get_code_line_numbers());
    g_signal_connect(line_check, "toggled", G_CALLBACK(on_code_line_numbers_toggled), NULL);
    gtk_box_append(GTK_BOX(line_row), line_label);
    gtk_box_append(GTK_BOX(line_row), line_check);
    gtk_box_append(GTK_BOX(box), line_row);

    GtkWidget *prompt_label = gtk_label_new(i18n_get("system_prompt"));
    gtk_widget_set_halign(prompt_label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), prompt_label);

    GtkWidget *prompt_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(prompt_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(prompt_scroll, -1, 96);
    gtk_widget_set_vexpand(prompt_scroll, TRUE);
    gtk_widget_add_css_class(prompt_scroll, "prompt-scroll");

    GtkWidget *prompt_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(prompt_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(prompt_view), FALSE);
    gtk_widget_add_css_class(prompt_view, "prompt-view");
    text_redraw_connect_text_view(prompt_view);
    GtkTextBuffer *prompt_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(prompt_view));
    g_signal_connect(prompt_buffer, "changed", G_CALLBACK(on_prompt_changed), NULL);

    char *saved_prompt = load_system_prompt();
    if (saved_prompt) {
        gtk_text_buffer_set_text(prompt_buffer, saved_prompt, -1);
        g_free(saved_prompt);
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(prompt_scroll), prompt_view);
    gtk_box_append(GTK_BOX(box), prompt_scroll);

    return box;
}