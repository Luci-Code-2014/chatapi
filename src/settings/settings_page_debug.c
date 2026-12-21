#include "settings/settings_page.h"
#include "i18n.h"
#include <stdio.h>
#include <string.h>
#include <gio/gio.h>

typedef struct {
    GtkWidget **labels;
    guint timeout_id;
} DebugData;

static guint32 read_portal_color_scheme(void) {
    GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!conn) return 0;

    GVariant *ret = g_dbus_connection_call_sync(
        conn,
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read",
        g_variant_new("(ss)", "org.freedesktop.appearance", "color-scheme"),
        G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL
    );
    g_object_unref(conn);
    if (!ret) return 0;

    GVariant *inner = NULL;
    g_variant_get(ret, "(v)", &inner);
    GVariant *val = g_variant_get_variant(inner);
    guint32 scheme = g_variant_get_uint32(val);
    g_variant_unref(val);
    g_variant_unref(inner);
    g_variant_unref(ret);
    return scheme;
}

static gboolean update_debug_info(gpointer user_data) {
    DebugData *d = (DebugData *)user_data;
    GtkWidget **labels = d->labels;

    for (int i = 0; i < 7; i++) {
        if (!labels[i] || !GTK_IS_LABEL(labels[i])) {
            return G_SOURCE_REMOVE;
        }
    }
    
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    long rss_total = 0;
    long rss_file = 0;
    long rss_shmem = 0;
    long rss_anon = 0;
    char threads[32] = "Unknown";
    
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "VmRSS:", 6) == 0) {
                sscanf(line, "VmRSS: %ld", &rss_total);
            } else if (strncmp(line, "RssFile:", 8) == 0) {
                sscanf(line, "RssFile: %ld", &rss_file);
            } else if (strncmp(line, "RssShmem:", 9) == 0) {
                sscanf(line, "RssShmem: %ld", &rss_shmem);
            } else if (strncmp(line, "RssAnon:", 8) == 0) {
                sscanf(line, "RssAnon: %ld", &rss_anon);
            } else if (strncmp(line, "Threads:", 8) == 0) {
                sscanf(line, "Threads: %31s", threads);
            }
        }
        fclose(f);
    }

    long rss_kb = rss_anon;
    if (rss_kb <= 0) {
        rss_kb = rss_total - rss_file - rss_shmem;
    }
    if (rss_kb < 0) rss_kb = 0;

    char buf[256];
    char mem_str[64];

    if (rss_kb >= 1024 * 1024) {
        g_snprintf(mem_str, sizeof(mem_str), "%.1f GB", (double)rss_kb / (1024.0 * 1024.0));
    } else if (rss_kb >= 1024) {
        g_snprintf(mem_str, sizeof(mem_str), "%.1f MB", (double)rss_kb / 1024.0);
    } else {
        g_snprintf(mem_str, sizeof(mem_str), "%ld KB", rss_kb);
    }

    GtkSettings *settings = gtk_settings_get_default();
    gboolean prefer_dark = FALSE;
    g_object_get(settings, "gtk-application-prefer-dark-theme", &prefer_dark, NULL);
    
    guint32 scheme = read_portal_color_scheme();
    const char *sys_theme = "Light";
    if (scheme == 1) sys_theme = "Dark";
    else if (scheme == 2) sys_theme = "Light";
    else sys_theme = "Unknown";

    const char *app_theme = i18n_get_current_theme();

    char *gtk_theme_name = NULL;
    g_object_get(settings, "gtk-theme-name", &gtk_theme_name, NULL);

    g_snprintf(buf, sizeof(buf), "%s: %s", i18n_get("debug_memory"), mem_str);
    gtk_label_set_text(GTK_LABEL(labels[0]), buf);
    
    g_snprintf(buf, sizeof(buf), "%s: %s", i18n_get("debug_threads"), threads);
    gtk_label_set_text(GTK_LABEL(labels[1]), buf);

    g_snprintf(buf, sizeof(buf), "%s: %s", i18n_get("debug_sys_theme"), sys_theme);
    gtk_label_set_text(GTK_LABEL(labels[2]), buf);
    
    g_snprintf(buf, sizeof(buf), "%s: %s", i18n_get("debug_app_theme"), app_theme);
    gtk_label_set_text(GTK_LABEL(labels[3]), buf);

    g_snprintf(buf, sizeof(buf), "%s: %s", i18n_get("debug_gtk_theme"), gtk_theme_name ? gtk_theme_name : "Unknown");
    gtk_label_set_text(GTK_LABEL(labels[4]), buf);

    GdkRGBA rgba = {0};
    if (prefer_dark) {
        gdk_rgba_parse(&rgba, "#1e1e1e");
        g_snprintf(buf, sizeof(buf), "Theme BG: #1e1e1e / rgb(%d, %d, %d)", (int)(rgba.red*255), (int)(rgba.green*255), (int)(rgba.blue*255));
        gtk_label_set_text(GTK_LABEL(labels[5]), buf);
    } else {
        gdk_rgba_parse(&rgba, "#ffffff");
        g_snprintf(buf, sizeof(buf), "Theme BG: #ffffff / rgb(%d, %d, %d)", (int)(rgba.red*255), (int)(rgba.green*255), (int)(rgba.blue*255));
        gtk_label_set_text(GTK_LABEL(labels[5]), buf);
    }

    GdkDisplay *display = gdk_display_get_default();
    g_snprintf(buf, sizeof(buf), "Display: %s", gdk_display_get_name(display));
    gtk_label_set_text(GTK_LABEL(labels[6]), buf);

    g_free(gtk_theme_name);
    return G_SOURCE_CONTINUE;
}

static void on_page_destroy(gpointer user_data) {
    DebugData *d = (DebugData *)user_data;
    if (d->timeout_id) {
        g_source_remove(d->timeout_id);
    }
    g_free(d->labels);
    g_free(d);
}

GtkWidget *settings_page_debug_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *title = gtk_label_new(i18n_get("settings_debug"));
    gtk_widget_add_css_class(title, "settings-page-title");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), title);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 20);

    GtkWidget **labels = g_new0(GtkWidget *, 7);
    for (int i = 0; i < 7; i++) {
        labels[i] = gtk_label_new("");
        gtk_widget_set_halign(labels[i], GTK_ALIGN_START);
        gtk_grid_attach(GTK_GRID(grid), labels[i], 0, i, 1, 1);
    }

    gtk_box_append(GTK_BOX(box), grid);

    DebugData *d = g_new0(DebugData, 1);
    d->labels = labels;
    
    update_debug_info(d);
    d->timeout_id = g_timeout_add_seconds(1, update_debug_info, d);

    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), box);
    gtk_widget_set_vexpand(scrolled, TRUE);

    g_object_set_data_full(G_OBJECT(scrolled), "debug_data", d, on_page_destroy);

    return scrolled;
}