#include "settings/settings_page.h"
#include "i18n.h"

static void on_lang_toggled(GtkCheckButton *btn, gpointer user_data) {
    if (gtk_check_button_get_active(btn)) {
        const char *lang_code = (const char *)user_data;
        i18n_set_lang(lang_code);
    }
}

GtkWidget *settings_page_language_new(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(box, 30);
    gtk_widget_set_margin_bottom(box, 30);
    gtk_widget_set_margin_start(box, 30);
    gtk_widget_set_margin_end(box, 30);

    GtkWidget *label = gtk_label_new(i18n_get("settings_language"));
    gtk_widget_add_css_class(label, "settings-page-title");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *radio_zh = gtk_check_button_new_with_label("简体中文");
    GtkWidget *radio_en = gtk_check_button_new_with_label("English");
    
    gtk_check_button_set_group(GTK_CHECK_BUTTON(radio_en), GTK_CHECK_BUTTON(radio_zh));
    
    if (g_strcmp0(i18n_get_current_lang(), "zh") == 0) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(radio_zh), TRUE);
    } else {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(radio_en), TRUE);
    }

    static char lang_zh[] = "zh";
    g_signal_connect(radio_zh, "toggled", G_CALLBACK(on_lang_toggled), lang_zh);
    static char lang_en[] = "en";
    g_signal_connect(radio_en, "toggled", G_CALLBACK(on_lang_toggled), lang_en);

    gtk_widget_set_margin_top(radio_zh, 10);
    gtk_widget_set_margin_top(radio_en, 10);
    
    gtk_box_append(GTK_BOX(box), radio_zh);
    gtk_box_append(GTK_BOX(box), radio_en);
    
    return box;
}