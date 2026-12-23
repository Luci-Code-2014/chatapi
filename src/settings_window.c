#include "settings_window.h"
#include "settings/settings_page.h"
#include "i18n.h"

static void on_list_row_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box;
    GtkStack *stack = GTK_STACK(user_data);
    if (row) {
        int index = gtk_list_box_row_get_index(row);
        char name[32];
        g_snprintf(name, sizeof(name), "page_%d", index);
        gtk_stack_set_visible_child_name(stack, name);
        
        GtkWidget *window = gtk_widget_get_ancestor(GTK_WIDGET(box), GTK_TYPE_WINDOW);
        if (window) {
            g_object_set_data(G_OBJECT(window), "active_index", GINT_TO_POINTER(index));
        }
    }
}

static GtkWidget *create_sidebar_row(const char *title) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    
    GtkWidget *label = gtk_label_new(title);
    gtk_widget_set_margin_start(label, 15);
    gtk_widget_set_margin_end(label, 15);
    gtk_widget_set_margin_top(label, 10);
    gtk_widget_set_margin_bottom(label, 10);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), label);

    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(line, -1, 1);
    gtk_widget_set_margin_start(line, 15);
    gtk_widget_set_margin_end(line, 15);
    gtk_widget_add_css_class(line, "separator-line");
    gtk_box_append(GTK_BOX(vbox), line);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), vbox);
    return row;
}

static void rebuild_window_content(GtkWidget *window, int active_index) {
    i18n_apply_theme_classes(window);
    i18n_apply_glass_classes(window);
    GtkWidget *old_main = gtk_window_get_child(GTK_WINDOW(window));
    if (old_main) {
        gtk_window_set_child(GTK_WINDOW(window), NULL);
    }

    gtk_window_set_title(GTK_WINDOW(window), i18n_get("settings"));

    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    GtkWidget *list = gtk_list_box_new();
    gtk_widget_set_size_request(list, 160, -1);
    gtk_widget_add_css_class(list, "settings-sidebar");

    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(stack), 260);
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_add_css_class(stack, "settings-content");

    gtk_stack_add_named(GTK_STACK(stack), settings_page_general_new(), "page_0");
    gtk_stack_add_named(GTK_STACK(stack), settings_page_appearance_new(), "page_1");
    gtk_stack_add_named(GTK_STACK(stack), settings_page_language_new(), "page_2");
    gtk_stack_add_named(GTK_STACK(stack), settings_page_about_new(), "page_3");
    gtk_stack_add_named(GTK_STACK(stack), settings_page_debug_new(), "page_4");
    gtk_stack_add_named(GTK_STACK(stack), settings_page_api_manager_new(), "page_5");

    GtkWidget *row_general = create_sidebar_row(i18n_get("settings_general"));
    GtkWidget *row_appearance = create_sidebar_row(i18n_get("settings_appearance"));
    GtkWidget *row_language = create_sidebar_row(i18n_get("settings_language"));
    GtkWidget *row_about = create_sidebar_row(i18n_get("settings_about"));
    GtkWidget *row_debug = create_sidebar_row(i18n_get("settings_debug"));
    GtkWidget *row_api = create_sidebar_row(i18n_get("settings_api"));

    gtk_list_box_append(GTK_LIST_BOX(list), row_general);
    gtk_list_box_append(GTK_LIST_BOX(list), row_appearance);
    gtk_list_box_append(GTK_LIST_BOX(list), row_language);
    gtk_list_box_append(GTK_LIST_BOX(list), row_about);
    gtk_list_box_append(GTK_LIST_BOX(list), row_debug);
    gtk_list_box_append(GTK_LIST_BOX(list), row_api);

    g_signal_connect(list, "row-selected", G_CALLBACK(on_list_row_selected), stack);
    
    GtkListBoxRow *row_to_select = GTK_LIST_BOX_ROW(row_general);
    if (active_index == 1) row_to_select = GTK_LIST_BOX_ROW(row_appearance);
    else if (active_index == 2) row_to_select = GTK_LIST_BOX_ROW(row_language);
    else if (active_index == 3) row_to_select = GTK_LIST_BOX_ROW(row_about);
    else if (active_index == 4) row_to_select = GTK_LIST_BOX_ROW(row_debug);
    else if (active_index == 5) row_to_select = GTK_LIST_BOX_ROW(row_api);
    
    gtk_list_box_select_row(GTK_LIST_BOX(list), row_to_select);

    gtk_box_append(GTK_BOX(main_box), list);
    gtk_box_append(GTK_BOX(main_box), stack);

    gtk_window_set_child(GTK_WINDOW(window), main_box);
}

static gboolean refresh_ui_idle(gpointer user_data) {
    GtkWindow *window = GTK_WINDOW(user_data);
    int active_index = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(window), "active_index"));
    rebuild_window_content(GTK_WIDGET(window), active_index);
    return G_SOURCE_REMOVE;
}

static void on_setting_changed(GObject *manager, gpointer user_data) {
    (void)manager;
    g_idle_add(refresh_ui_idle, user_data);
}

void settings_window_show(GtkWindow *parent) {
    GtkWidget *window = gtk_window_new();
    gtk_window_set_default_size(GTK_WINDOW(window), 700, 500);
    gtk_window_set_transient_for(GTK_WINDOW(window), parent);
    gtk_window_set_modal(GTK_WINDOW(window), TRUE);
    gtk_widget_add_css_class(window, "settings-window");

    g_object_set_data(G_OBJECT(window), "active_index", GINT_TO_POINTER(0));

    g_signal_connect_object(i18n_get_manager(), "language-changed", G_CALLBACK(on_setting_changed), window, 0);
    g_signal_connect_object(i18n_get_manager(), "theme-changed", G_CALLBACK(on_setting_changed), window, 0);
    g_signal_connect_object(i18n_get_manager(), "code-lines-changed", G_CALLBACK(on_setting_changed), window, 0);
    g_signal_connect_object(i18n_get_manager(), "glass-changed", G_CALLBACK(on_setting_changed), window, 0);

    rebuild_window_content(window, 0);

    gtk_window_present(GTK_WINDOW(window));
}