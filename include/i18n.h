#ifndef I18N_H
#define I18N_H

#include <gtk/gtk.h>

void i18n_init(void);
const char *i18n_get(const char *key);
const char *i18n_get_current_lang(void);
void i18n_set_lang(const char *lang_code);
GObject *i18n_get_manager(void);
const char *i18n_get_current_theme(void);
void i18n_set_theme(const char *theme_code);
void i18n_apply_theme_classes(GtkWidget *window);
void i18n_set_font(const char *font_css);
void i18n_apply_font(const char *family, int size);
const char *i18n_get_liquid_glass(void);
void i18n_set_liquid_glass(const char *mode);
void i18n_apply_glass_classes(GtkWidget *window);
gboolean i18n_get_code_line_numbers(void);
void i18n_set_code_line_numbers(gboolean enabled);

#endif