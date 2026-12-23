#ifndef CHAT_VIEW_H
#define CHAT_VIEW_H

#include <gtk/gtk.h>
#include <sqlite3.h>

GtkWidget *chat_view_new(void);
void chat_view_set_context(sqlite3 *db, GListStore *session_store);
void chat_view_set_sidebar(GtkWidget *sidebar);
void chat_view_load_session(int session_id);
gboolean chat_view_is_new_session(void);
gboolean chat_view_is_current_session(int session_id);

#endif