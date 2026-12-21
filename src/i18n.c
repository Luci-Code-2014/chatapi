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
    N_SIGNALS
};

static guint signals[N_SIGNALS];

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
}

static void i18n_manager_init(I18nManager *self) {
    (void)self;
}

static I18nManager *manager = NULL;
static JsonObject *translations = NULL;
static char *current_lang = NULL;
static char *current_theme = NULL;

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

void i18n_init(void) {
    if (!manager) {
        manager = g_object_new(i18n_manager_get_type(), NULL);
    }
    if (!current_theme) {
        current_theme = g_strdup("dark");
    }
    if (!current_lang) {
        const char *env = g_getenv("LANG");
        current_lang = g_strdup((env && strncmp(env, "zh", 2) == 0) ? "zh" : "zh");
    }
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
    if (g_strcmp0(current_theme, theme_code) == 0) return;
    g_free(current_theme);
    current_theme = g_strdup(theme_code);
    if (manager) {
        g_signal_emit(manager, signals[SIGNAL_THEME_CHANGED], 0);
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