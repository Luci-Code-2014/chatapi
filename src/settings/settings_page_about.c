#include "settings/settings_page.h"
#include "i18n.h"

GtkWidget *settings_page_about_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *label = gtk_label_new(i18n_get("settings_about"));
    gtk_widget_add_css_class(label, "settings-page-title");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 20);

    GtkWidget *ver_label = gtk_label_new(i18n_get("about_version"));
    gtk_widget_set_halign(ver_label, GTK_ALIGN_START);
    GtkWidget *ver_value = gtk_label_new("1.0.0");
    gtk_widget_set_halign(ver_value, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), ver_label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ver_value, 1, 0, 1, 1);

    GtkWidget *author_label = gtk_label_new(i18n_get("about_author"));
    gtk_widget_set_halign(author_label, GTK_ALIGN_START);
    GtkWidget *author_value = gtk_label_new("luci (https://github.com/Luci-Code-2014)");
    gtk_widget_set_halign(author_value, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), author_label, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), author_value, 1, 1, 1, 1);

    GtkWidget *program_label = gtk_label_new(i18n_get("about_program"));
    gtk_widget_set_halign(program_label, GTK_ALIGN_START);
    GtkWidget *program_value = gtk_label_new("https://github.com/Luci-Code-2014/chatapi");
    gtk_widget_set_halign(program_value, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), program_label, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), program_value, 1, 2, 1, 1);

    gtk_box_append(GTK_BOX(box), grid);

    return box;
}