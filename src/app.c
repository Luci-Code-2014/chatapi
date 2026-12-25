#include "app.h"
#include "sidebar.h"
#include "chat_view.h"
#include "chat_session.h"
#include "db.h"
#include "i18n.h"

static void close_app_db(gpointer data) {
    if (data) sqlite3_close((sqlite3 *)data);
}

static void on_app_theme_changed(GObject *manager, gpointer user_data) {
    (void)manager;
    i18n_apply_theme_classes(GTK_WIDGET(user_data));
    i18n_apply_glass_classes(GTK_WIDGET(user_data));
}

static void load_css(void) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(css, "/com/chatapi/style.css");
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
    );
    g_object_unref(css);
}

static void on_paned_position_changed(GObject *object, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; (void)user_data;
    GtkPaned *paned = GTK_PANED(object);
    int total_width = gtk_widget_get_width(GTK_WIDGET(paned));
    if (total_width <= 0) return;

    int min_pos = (int)(total_width * 0.10);
    int max_pos = (int)(total_width * 0.60);
    int current_pos = gtk_paned_get_position(paned);

    if (current_pos < min_pos) gtk_paned_set_position(paned, min_pos);
    else if (current_pos > max_pos) gtk_paned_set_position(paned, max_pos);
}

void app_activate(GtkApplication *app, gpointer user_data) {
    (void)user_data;

    GtkSettings *settings = gtk_settings_get_default();
    g_object_set(settings,
        "gtk-enable-input-feedback-sounds", FALSE,
        "gtk-error-bell", FALSE,
        NULL);

    i18n_init();
    load_css();

    sqlite3 *db = db_init();
    GListStore *session_store = g_list_store_new(CHAT_TYPE_SESSION);
    db_load_sessions(db, session_store);

    GtkWidget *window = gtk_application_window_new(app);
    gtk_window_set_icon_name(GTK_WINDOW(window), "wayland");
    g_object_set_data_full(G_OBJECT(window), "chatapi-db", db, close_app_db);
    g_object_set_data_full(G_OBJECT(window), "chatapi-session-store", session_store, g_object_unref);
    gtk_window_set_title(GTK_WINDOW(window), i18n_get("app_title"));
    gtk_window_set_default_size(GTK_WINDOW(window), 1000, 700);
    gtk_window_maximize(GTK_WINDOW(window));
    gtk_widget_add_css_class(window, "app-window");

    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_add_css_class(paned, "main-paned");

    GtkWidget *sidebar = sidebar_new(session_store, db);
    GtkWidget *chat = chat_view_new();
    chat_view_set_context(db, session_store);
    chat_view_set_sidebar(sidebar);

    gtk_paned_set_start_child(GTK_PANED(paned), sidebar);
    gtk_paned_set_end_child(GTK_PANED(paned), chat);
    gtk_paned_set_position(GTK_PANED(paned), 240);

    g_signal_connect(paned, "notify::position", G_CALLBACK(on_paned_position_changed), NULL);

    i18n_apply_theme_classes(window);
    i18n_apply_glass_classes(window);
    g_signal_connect_object(i18n_get_manager(), "glass-changed",
                            G_CALLBACK(on_app_theme_changed), window, 0);
    g_signal_connect_object(i18n_get_manager(), "theme-changed",
                            G_CALLBACK(on_app_theme_changed), window, 0);

    gtk_window_set_child(GTK_WINDOW(window), paned);
    gtk_window_present(GTK_WINDOW(window));
}