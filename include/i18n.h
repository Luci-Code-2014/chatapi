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
void i18n_set_font(const char *font_css);
void i18n_apply_font(const char *family, int size);
const char *i18n_get_liquid_glass(void);
void i18n_set_liquid_glass(const char *mode);
void i18n_apply_glass_classes(GtkWidget *window);

#endif