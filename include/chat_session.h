#ifndef CHAT_SESSION_H
#define CHAT_SESSION_H

#include <glib-object.h>

G_BEGIN_DECLS

#define CHAT_TYPE_SESSION (chat_session_get_type())
G_DECLARE_FINAL_TYPE(ChatSession, chat_session, CHAT, SESSION, GObject)

ChatSession *chat_session_new(const char *name);

int chat_session_get_id(ChatSession *self);
void chat_session_set_id(ChatSession *self, int id);
int chat_session_get_pinned(ChatSession *self);
void chat_session_set_pinned(ChatSession *self, int pinned);
gboolean chat_session_get_selected(ChatSession *self);
void chat_session_set_selected(ChatSession *self, gboolean selected);

const char *chat_session_get_name(ChatSession *self);
void chat_session_set_name(ChatSession *self, const char *name);

G_END_DECLS

#endif