#ifndef SETTINGS_PAGE_H
#define SETTINGS_PAGE_H

#include <gtk/gtk.h>

GtkWidget *settings_page_general_new(void);
GtkWidget *settings_page_appearance_new(void);
GtkWidget *settings_page_language_new(void);
GtkWidget *settings_page_about_new(void);
GtkWidget *settings_page_debug_new(void);
GtkWidget *settings_page_api_manager_new(void);

#endif