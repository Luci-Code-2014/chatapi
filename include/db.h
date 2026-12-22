#ifndef DB_H
#define DB_H

#include <gtk/gtk.h>
#include <sqlite3.h>
#include "chat_session.h"

typedef void (*MessageCallback)(int id, const char *role, const char *content, gpointer user_data);

sqlite3 *db_init(void);
void db_load_sessions(sqlite3 *db, GListStore *store);
void db_insert_session(sqlite3 *db, ChatSession *session);
void db_update_session_name(sqlite3 *db, ChatSession *session);
void db_update_session_name_by_id(sqlite3 *db, int session_id, const char *name);
void db_delete_session(sqlite3 *db, ChatSession *session);
void db_pin_session(sqlite3 *db, ChatSession *session, int pinned);
void db_get_messages(sqlite3 *db, int session_id, MessageCallback cb, gpointer user_data);
int db_insert_message(sqlite3 *db, int session_id, const char *role, const char *content);
void db_delete_messages_from_id(sqlite3 *db, int session_id, int message_id);

#endif