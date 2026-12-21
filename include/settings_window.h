#ifndef SETTINGS_WINDOW_H
#define SETTINGS_WINDOW_H

#include <gtk/gtk.h>
#include "settings/settings_page.h"

GtkWidget *settings_page_general_new(void);
GtkWidget *settings_page_appearance_new(void);
GtkWidget *settings_page_language_new(void);
GtkWidget *settings_page_about_new(void);
GtkWidget *settings_page_debug_new(void);
void settings_window_show(GtkWindow *parent);

#endif