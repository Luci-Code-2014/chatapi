#include "i18n.h"
#include <json-glib/json-glib.h>
#include <glib/gstdio.h>
#include <gio/gio.h>
#include <string.h>
#include <gtk/gtk.h>

typedef struct {
    GObject parent_instance;
} I18nManager;

typedef struct {
    GObjectClass parent_class;
} I18nManagerClass;

enum {
    SIGNAL_LANGUAGE_CHANGED,
    SIGNAL_THEME_CHANGED,
    SIGNAL_GLASS_CHANGED,
    SIGNAL_CODE_LINES_CHANGED,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

GType i18n_manager_get_type(void);
G_DEFINE_TYPE(I18nManager, i18n_manager, G_TYPE_OBJECT)
static void load_font_from_json(void);

static void i18n_manager_class_init(I18nManagerClass *klass) {
    (void)klass;
    signals[SIGNAL_LANGUAGE_CHANGED] = g_signal_new(
        "language-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, NULL, NULL, NULL,
        G_TYPE_NONE, 0
    );
    signals[SIGNAL_THEME_CHANGED] = g_signal_new(
        "theme-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, NULL, NULL, NULL,
        G_TYPE_NONE, 0
    );
    signals[SIGNAL_GLASS_CHANGED] = g_signal_new(
        "glass-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, NULL, NULL, NULL,
        G_TYPE_NONE, 0
    );
    signals[SIGNAL_CODE_LINES_CHANGED] = g_signal_new(
        "code-lines-changed",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, NULL, NULL, NULL,
        G_TYPE_NONE, 0
    );
}

static void i18n_manager_init(I18nManager *self) {
    (void)self;
}

static I18nManager *manager = NULL;
static JsonObject *translations = NULL;
static char *current_lang = NULL;
static char *current_theme = NULL;
static char *current_glass = NULL;
static gboolean current_code_line_numbers = FALSE;

static void load_translations(const char *lang_code) {
    if (translations) {
        json_object_unref(translations);
        translations = NULL;
    }

    const char *filename = "zh.json";
    if (lang_code && strncmp(lang_code, "en", 2) == 0) {
        filename = "en.json";
    }

    char *resource_path = g_strdup_printf("/com/chatapi/languages/%s", filename);
    GBytes *bytes = g_resources_lookup_data(resource_path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    g_free(resource_path);
    if (bytes) {
        gsize size = 0;
        const char *data = g_bytes_get_data(bytes, &size);
        JsonParser *parser = json_parser_new();
        GError *error = NULL;
        if (json_parser_load_from_data(parser, data, (gssize)size, &error)) {
            JsonNode *root = json_parser_get_root(parser);
            if (JSON_NODE_HOLDS_OBJECT(root)) {
                translations = json_node_dup_object(root);
            }
        } else if (error) {
            g_printerr("Failed to load language resource: %s\n", error->message);
            g_error_free(error);
        }
        g_object_unref(parser);
        g_bytes_unref(bytes);
    }
}

static void load_glass_setting(void) {
    g_free(current_glass);
    current_glass = g_strdup("off");
    char *path = g_build_filename(g_get_user_config_dir(), "chatapi", "config.json", NULL);
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        JsonParser *parser = json_parser_new();
        if (json_parser_load_from_file(parser, path, NULL)) {
            JsonNode *root = json_parser_get_root(parser);
            if (root && JSON_NODE_HOLDS_OBJECT(root)) {
                JsonObject *obj = json_node_get_object(root);
                if (json_object_has_member(obj, "liquid_glass")) {
                    const char *mode = json_object_get_string_member(obj, "liquid_glass");
                    if (g_strcmp0(mode, "light") == 0 || g_strcmp0(mode, "high") == 0) {
                        g_free(current_glass);
                        current_glass = g_strdup(mode);
                    }
                }
                if (json_object_has_member(obj, "code_block_lines")) {
                    current_code_line_numbers = json_object_get_boolean_member(obj, "code_block_lines");
                }
            }
        }
        g_object_unref(parser);
    }
    g_free(path);
}

static void save_glass_setting(const char *mode) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "config.json", NULL);

    JsonParser *parser = NULL;
    JsonNode *root = NULL;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        parser = json_parser_new();
        if (json_parser_load_from_file(parser, path, NULL)) {
            JsonNode *existing = json_parser_get_root(parser);
            if (existing && JSON_NODE_HOLDS_OBJECT(existing)) {
                root = json_node_copy(existing);
            }
        }
    }
    if (!root) {
        root = json_node_new(JSON_NODE_OBJECT);
        json_node_set_object(root, json_object_new());
    }
    JsonObject *obj = json_node_get_object(root);
    json_object_set_string_member(obj, "liquid_glass", mode);
    json_object_set_boolean_member(obj, "code_block_lines", current_code_line_numbers);

    JsonGenerator *gen = json_generator_new();
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);
    json_generator_set_indent(gen, 4);
    json_generator_to_file(gen, path, NULL);

    g_object_unref(gen);
    json_node_free(root);
    if (parser) g_object_unref(parser);
    g_free(path);
    g_free(app_dir);
}

static void load_theme_setting(void) {
    g_free(current_theme);
    current_theme = g_strdup("dark");
    char *path = g_build_filename(g_get_user_config_dir(), "chatapi", "config.json", NULL);
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        JsonParser *parser = json_parser_new();
        if (json_parser_load_from_file(parser, path, NULL)) {
            JsonNode *root = json_parser_get_root(parser);
            if (root && JSON_NODE_HOLDS_OBJECT(root)) {
                JsonObject *obj = json_node_get_object(root);
                if (json_object_has_member(obj, "theme")) {
                    const char *mode = json_object_get_string_member(obj, "theme");
                    if (g_strcmp0(mode, "light") == 0 || g_strcmp0(mode, "dark") == 0) {
                        g_free(current_theme);
                        current_theme = g_strdup(mode);
                    }
                }
            }
        }
        g_object_unref(parser);
    }
    g_free(path);
}

static void save_theme_setting(const char *mode) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "config.json", NULL);

    JsonParser *parser = NULL;
    JsonNode *root = NULL;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        parser = json_parser_new();
        if (json_parser_load_from_file(parser, path, NULL)) {
            JsonNode *existing = json_parser_get_root(parser);
            if (existing && JSON_NODE_HOLDS_OBJECT(existing)) {
                root = json_node_copy(existing);
            }
        }
    }
    if (!root) {
        root = json_node_new(JSON_NODE_OBJECT);
        json_node_set_object(root, json_object_new());
    }
    JsonObject *obj = json_node_get_object(root);
    json_object_set_string_member(obj, "theme", mode);

    JsonGenerator *gen = json_generator_new();
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);
    json_generator_set_indent(gen, 4);
    json_generator_to_file(gen, path, NULL);

    g_object_unref(gen);
    json_node_free(root);
    if (parser) g_object_unref(parser);
    g_free(path);
    g_free(app_dir);
}

static void apply_gtk_theme_preference(void) {
    GtkSettings *settings = gtk_settings_get_default();
    if (!settings) return;
    gboolean prefer_dark = g_strcmp0(i18n_get_current_theme(), "light") != 0;
    g_object_set(settings, "gtk-application-prefer-dark-theme", prefer_dark, NULL);
}

void i18n_init(void) {
    if (!manager) {
        manager = g_object_new(i18n_manager_get_type(), NULL);
    }
    load_theme_setting();
    apply_gtk_theme_preference();
    if (!current_lang) {
        const char *env = g_getenv("LANG");
        (void)env;
        current_lang = g_strdup("zh");
    }
    load_glass_setting();
    load_translations(current_lang);
    load_font_from_json();
}

const char *i18n_get(const char *key) {
    if (translations && json_object_has_member(translations, key)) {
        return json_object_get_string_member(translations, key);
    }
    return key;
}

const char *i18n_get_current_lang(void) {
    return current_lang ? current_lang : "zh";
}

void i18n_set_lang(const char *lang_code) {
    if (!lang_code) return;
    if (g_strcmp0(current_lang, lang_code) == 0) return;
    g_free(current_lang);
    current_lang = g_strdup(lang_code);
    load_translations(current_lang);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_LANGUAGE_CHANGED], 0);
    }
}

GObject *i18n_get_manager(void) {
    if (!manager) {
        manager = g_object_new(i18n_manager_get_type(), NULL);
    }
    return G_OBJECT(manager);
}

const char *i18n_get_current_theme(void) {
    return current_theme ? current_theme : "dark";
}

void i18n_set_theme(const char *theme_code) {
    if (!theme_code) return;
    const char *normalized = "dark";
    if (g_strcmp0(theme_code, "light") == 0) normalized = "light";
    if (g_strcmp0(current_theme, normalized) == 0) return;
    g_free(current_theme);
    current_theme = g_strdup(normalized);
    apply_gtk_theme_preference();
    save_theme_setting(normalized);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_THEME_CHANGED], 0);
    }
}

void i18n_apply_theme_classes(GtkWidget *window) {
    if (!window) return;
    gtk_widget_remove_css_class(window, "theme-light");
    gtk_widget_remove_css_class(window, "theme-dark");
    if (g_strcmp0(i18n_get_current_theme(), "light") == 0) {
        gtk_widget_add_css_class(window, "theme-light");
    } else {
        gtk_widget_add_css_class(window, "theme-dark");
    }
}

const char *i18n_get_liquid_glass(void) {
    return current_glass ? current_glass : "off";
}

void i18n_set_liquid_glass(const char *mode) {
    const char *normalized = "off";
    if (g_strcmp0(mode, "light") == 0) normalized = "light";
    else if (g_strcmp0(mode, "high") == 0) normalized = "high";
    if (g_strcmp0(i18n_get_liquid_glass(), normalized) == 0) return;

    g_free(current_glass);
    current_glass = g_strdup(normalized);
    save_glass_setting(normalized);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_GLASS_CHANGED], 0);
    }
}

void i18n_apply_glass_classes(GtkWidget *window) {
    if (!window) return;
    gtk_widget_remove_css_class(window, "glass-light");
    gtk_widget_remove_css_class(window, "glass-high");
    const char *mode = i18n_get_liquid_glass();
    if (g_strcmp0(mode, "light") == 0) {
        gtk_widget_add_css_class(window, "glass-light");
    } else if (g_strcmp0(mode, "high") == 0) {
        gtk_widget_add_css_class(window, "glass-high");
    }
}

gboolean i18n_get_code_line_numbers(void) {
    return current_code_line_numbers;
}

static void save_code_line_setting(gboolean enabled) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *path = g_build_filename(app_dir, "config.json", NULL);

    JsonParser *parser = NULL;
    JsonNode *root = NULL;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        parser = json_parser_new();
        if (json_parser_load_from_file(parser, path, NULL)) {
            JsonNode *existing = json_parser_get_root(parser);
            if (existing && JSON_NODE_HOLDS_OBJECT(existing)) {
                root = json_node_copy(existing);
            }
        }
    }
    if (!root) {
        root = json_node_new(JSON_NODE_OBJECT);
        json_node_set_object(root, json_object_new());
    }
    JsonObject *obj = json_node_get_object(root);
    json_object_set_boolean_member(obj, "code_block_lines", enabled);
    if (current_glass) json_object_set_string_member(obj, "liquid_glass", current_glass);

    JsonGenerator *gen = json_generator_new();
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);
    json_generator_set_indent(gen, 4);
    json_generator_to_file(gen, path, NULL);

    g_object_unref(gen);
    json_node_free(root);
    if (parser) g_object_unref(parser);
    g_free(path);
    g_free(app_dir);
}

void i18n_set_code_line_numbers(gboolean enabled) {
    if (current_code_line_numbers == enabled) return;
    current_code_line_numbers = enabled;
    save_code_line_setting(enabled);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_CODE_LINES_CHANGED], 0);
    }
}

static char *current_font_css = NULL;
static GtkCssProvider *global_font_provider = NULL;

static void apply_global_font(const char *family, int size) {
    if (!family || !*family) family = "Sans";
    if (size <= 0) size = 12;

    if (!global_font_provider) {
        global_font_provider = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(global_font_provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1
        );
    }

    char *css = g_strdup_printf("font-family: \"%s\"; font-size: %dpt;", family, size);
    char *sidebar_css = g_strdup_printf("font-size: %.2fpt;", size * 0.95);
    char *full_css = g_strdup_printf(
        "* { %s } .sidebar, .sidebar label, .sidebar button { %s }",
        css, sidebar_css
    );
    gtk_css_provider_load_from_string(global_font_provider, full_css);
    g_free(full_css);
    g_free(sidebar_css);
    g_free(css);
}

void i18n_set_font(const char *font_css) {
    g_free(current_font_css);
    current_font_css = g_strdup(font_css);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_THEME_CHANGED], 0);
    }
}

void i18n_apply_font(const char *family, int size) {
    apply_global_font(family, size);
    char *css = g_strdup_printf("font-family: \"%s\"; font-size: %dpt;",
                                (family && *family) ? family : "Sans",
                                size > 0 ? size : 12);
    i18n_set_font(css);
    g_free(css);
}

static void load_font_from_json(void) {
    const char *config_dir = g_get_user_config_dir();
    char *app_dir = g_build_filename(config_dir, "chatapi", NULL);
    char *path = g_build_filename(app_dir, "font.json", NULL);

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

                apply_global_font(font, size);
            }
        }
        if (error) g_error_free(error);
        g_object_unref(parser);
    }
    g_free(path);
    g_free(app_dir);
}