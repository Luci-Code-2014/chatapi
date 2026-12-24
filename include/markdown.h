#ifndef MARKDOWN_H
#define MARKDOWN_H

#include <gtk/gtk.h>

GtkWidget *markdown_view_new(void);
void markdown_view_set_markdown(GtkWidget *view, const char *markdown);
char *markdown_to_plain_text(const char *markdown);

#endif
