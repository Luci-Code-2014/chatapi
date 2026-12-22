#include "db.h"
#include <stdio.h>
#include <stdlib.h>
#include <glib/gstdio.h>

sqlite3 *db_init(void) {
    const char *user_data_dir = g_get_user_data_dir();
    char *app_dir = g_build_filename(user_data_dir, "chatapi", NULL);
    g_mkdir_with_parents(app_dir, 0755);
    char *db_path = g_build_filename(app_dir, "chatapi.db", NULL);

    sqlite3 *db;
    int rc = sqlite3_open(db_path, &db);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Cannot open database at %s: %s\n", db_path, sqlite3_errmsg(db));
        g_free(app_dir);
        g_free(db_path);
        return NULL;
    }

    const char *sql =
        "CREATE TABLE IF NOT EXISTS sessions ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT NOT NULL,"
        "pinned INTEGER DEFAULT 0"
        ");"
        "CREATE TABLE IF NOT EXISTS messages ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "session_id INTEGER NOT NULL,"
        "role TEXT NOT NULL,"
        "content TEXT NOT NULL,"
        "created_at DATETIME DEFAULT CURRENT_TIMESTAMP"
        ");";
    char *err_msg = NULL;
    rc = sqlite3_exec(db, sql, 0, 0, &err_msg);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "SQL error: %s\n", err_msg);
        sqlite3_free(err_msg);
    }

    g_free(app_dir);
    g_free(db_path);
    return db;
}

void db_load_sessions(sqlite3 *db, GListStore *store) {
    if (!db) return;
    const char *sql = "SELECT id, name, pinned FROM sessions ORDER BY pinned DESC, id ASC";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int id = sqlite3_column_int(stmt, 0);
        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        int pinned = sqlite3_column_int(stmt, 2);

        ChatSession *session = chat_session_new(name);
        chat_session_set_id(session, id);
        chat_session_set_pinned(session, pinned);
        g_list_store_append(store, session);
        g_object_unref(session);
    }
    sqlite3_finalize(stmt);
}

void db_insert_session(sqlite3 *db, ChatSession *session) {
    if (!db) return;
    const char *sql = "INSERT INTO sessions (name, pinned) VALUES (?, 0)";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, chat_session_get_name(session), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        chat_session_set_id(session, (int)sqlite3_last_insert_rowid(db));
        sqlite3_finalize(stmt);
    }
}

void db_update_session_name(sqlite3 *db, ChatSession *session) {
    if (!db) return;
    const char *sql = "UPDATE sessions SET name = ? WHERE id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, chat_session_get_name(session), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, chat_session_get_id(session));
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void db_update_session_name_by_id(sqlite3 *db, int session_id, const char *name) {
    if (!db || !name) return;
    const char *sql = "UPDATE sessions SET name = ? WHERE id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, session_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void db_delete_session(sqlite3 *db, ChatSession *session) {
    if (!db) return;
    int id = chat_session_get_id(session);
    const char *sql1 = "DELETE FROM messages WHERE session_id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql1, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    const char *sql2 = "DELETE FROM sessions WHERE id = ?";
    if (sqlite3_prepare_v2(db, sql2, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void db_pin_session(sqlite3 *db, ChatSession *session, int pinned) {
    if (!db) return;
    const char *sql = "UPDATE sessions SET pinned = ? WHERE id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, pinned);
        sqlite3_bind_int(stmt, 2, chat_session_get_id(session));
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void db_get_messages(sqlite3 *db, int session_id, MessageCallback cb, gpointer user_data) {
    if (!db) return;
    const char *sql = "SELECT id, role, content FROM messages WHERE session_id = ? ORDER BY id ASC";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, session_id);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int id = sqlite3_column_int(stmt, 0);
            const char *role = (const char *)sqlite3_column_text(stmt, 1);
            const char *content = (const char *)sqlite3_column_text(stmt, 2);
            if (role && content) cb(id, role, content, user_data);
        }
        sqlite3_finalize(stmt);
    }
}

int db_insert_message(sqlite3 *db, int session_id, const char *role, const char *content) {
    if (!db) return -1;
    const char *sql = "INSERT INTO messages (session_id, role, content) VALUES (?, ?, ?)";
    sqlite3_stmt *stmt;
    int id = -1;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, session_id);
        sqlite3_bind_text(stmt, 2, role, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, content, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            id = (int)sqlite3_last_insert_rowid(db);
        }
        sqlite3_finalize(stmt);
    }
    return id;
}

void db_delete_messages_from_id(sqlite3 *db, int session_id, int message_id) {
    if (!db) return;
    const char *sql = "DELETE FROM messages WHERE session_id = ? AND id >= ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, session_id);
        sqlite3_bind_int(stmt, 2, message_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}