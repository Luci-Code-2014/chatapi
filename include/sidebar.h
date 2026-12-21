#ifndef SIDEBAR_H
#define SIDEBAR_H

#include <gtk/gtk.h>
#include <sqlite3.h>
#include "chat_session.h"

GtkWidget *sidebar_new(GListStore *session_store, sqlite3 *db);
ChatSession *sidebar_create_new_session(GtkWidget *sidebar);

#endif