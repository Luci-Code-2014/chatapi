#include "settings/settings_page.h"
#include "i18n.h"

static void on_theme_toggled(GtkCheckButton *btn, gpointer user_data) {
    if (gtk_check_button_get_active(btn)) {
        const char *theme_code = (const char *)user_data;
        i18n_set_theme(theme_code);
    }
}

static void on_glass_toggled(GtkCheckButton *btn, gpointer user_data) {
    if (gtk_check_button_get_active(btn)) {
        const char *glass_mode = (const char *)user_data;
        i18n_set_liquid_glass(glass_mode);
    }
}

GtkWidget *settings_page_appearance_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *label = gtk_label_new(i18n_get("settings_appearance"));
    gtk_widget_add_css_class(label, "settings-page-title");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *radio_light = gtk_check_button_new_with_label(i18n_get("theme_light"));
    GtkWidget *radio_dark = gtk_check_button_new_with_label(i18n_get("theme_dark"));

    gtk_check_button_set_group(GTK_CHECK_BUTTON(radio_dark), GTK_CHECK_BUTTON(radio_light));

    const char *current = i18n_get_current_theme();
    if (g_strcmp0(current, "dark") == 0) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(radio_dark), TRUE);
    } else {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(radio_light), TRUE);
    }

    static char theme_light[] = "light";
    g_signal_connect(radio_light, "toggled", G_CALLBACK(on_theme_toggled), theme_light);
    static char theme_dark[] = "dark";
    g_signal_connect(radio_dark, "toggled", G_CALLBACK(on_theme_toggled), theme_dark);

    gtk_widget_set_margin_top(radio_light, 10);
    gtk_widget_set_margin_top(radio_dark, 10);

    gtk_box_append(GTK_BOX(box), radio_light);
    gtk_box_append(GTK_BOX(box), radio_dark);

    GtkWidget *glass_title = gtk_label_new(i18n_get("liquid_glass"));
    gtk_widget_add_css_class(glass_title, "settings-section");
    gtk_widget_set_halign(glass_title, GTK_ALIGN_START);
    gtk_widget_set_margin_top(glass_title, 12);
    gtk_box_append(GTK_BOX(box), glass_title);

    GtkWidget *glass_off_radio = gtk_check_button_new_with_label(i18n_get("liquid_glass_off"));
    GtkWidget *glass_light_radio = gtk_check_button_new_with_label(i18n_get("liquid_glass_light"));
    GtkWidget *glass_high_radio = gtk_check_button_new_with_label(i18n_get("liquid_glass_high"));
    gtk_check_button_set_group(GTK_CHECK_BUTTON(glass_light_radio), GTK_CHECK_BUTTON(glass_off_radio));
    gtk_check_button_set_group(GTK_CHECK_BUTTON(glass_high_radio), GTK_CHECK_BUTTON(glass_off_radio));

    const char *glass_current = i18n_get_liquid_glass();
    if (g_strcmp0(glass_current, "light") == 0) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(glass_light_radio), TRUE);
    } else if (g_strcmp0(glass_current, "high") == 0) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(glass_high_radio), TRUE);
    } else {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(glass_off_radio), TRUE);
    }

    static char glass_off[] = "off";
    static char glass_light[] = "light";
    static char glass_high[] = "high";
    g_signal_connect(glass_off_radio, "toggled", G_CALLBACK(on_glass_toggled), glass_off);
    g_signal_connect(glass_light_radio, "toggled", G_CALLBACK(on_glass_toggled), glass_light);
    g_signal_connect(glass_high_radio, "toggled", G_CALLBACK(on_glass_toggled), glass_high);

    gtk_box_append(GTK_BOX(box), glass_off_radio);
    gtk_box_append(GTK_BOX(box), glass_light_radio);
    gtk_box_append(GTK_BOX(box), glass_high_radio);

    return box;
}