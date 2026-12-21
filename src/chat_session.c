#include "chat_session.h"

struct _ChatSession {
    GObject parent_instance;
    int id;
    int pinned;
    gboolean selected;
    char *name;
};

G_DEFINE_TYPE(ChatSession, chat_session, G_TYPE_OBJECT)

enum {
    PROP_0,
    PROP_ID,
    PROP_PINNED,
    PROP_SELECTED,
    PROP_NAME,
    N_PROPS
};

static GParamSpec *properties[N_PROPS];

static void chat_session_finalize(GObject *object) {
    ChatSession *self = CHAT_SESSION(object);
    g_free(self->name);
    G_OBJECT_CLASS(chat_session_parent_class)->finalize(object);
}

static void chat_session_get_property(GObject *object, guint prop_id, GValue *value, GParamSpec *pspec) {
    ChatSession *self = CHAT_SESSION(object);
    switch (prop_id) {
        case PROP_ID: g_value_set_int(value, self->id); break;
        case PROP_PINNED: g_value_set_int(value, self->pinned); break;
        case PROP_SELECTED: g_value_set_boolean(value, self->selected); break;
        case PROP_NAME: g_value_set_string(value, self->name); break;
        default: G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
    }
}

static void chat_session_set_property(GObject *object, guint prop_id, const GValue *value, GParamSpec *pspec) {
    ChatSession *self = CHAT_SESSION(object);
    switch (prop_id) {
        case PROP_ID: self->id = g_value_get_int(value); break;
        case PROP_PINNED: self->pinned = g_value_get_int(value); break;
        case PROP_SELECTED: chat_session_set_selected(self, g_value_get_boolean(value)); break;
        case PROP_NAME: chat_session_set_name(self, g_value_get_string(value)); break;
        default: G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
    }
}

static void chat_session_class_init(ChatSessionClass *klass) {
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = chat_session_finalize;
    object_class->get_property = chat_session_get_property;
    object_class->set_property = chat_session_set_property;

    properties[PROP_ID] = g_param_spec_int("id", "ID", "Session ID", -1, G_MAXINT, -1, G_PARAM_READWRITE);
    properties[PROP_PINNED] = g_param_spec_int("pinned", "Pinned", "Pinned", 0, 1, 0, G_PARAM_READWRITE);
    properties[PROP_SELECTED] = g_param_spec_boolean("selected", "Selected", "Selected", FALSE, G_PARAM_READWRITE);
    properties[PROP_NAME] = g_param_spec_string("name", "Name", "Session Name", NULL, G_PARAM_READWRITE);

    g_object_class_install_properties(object_class, N_PROPS, properties);
}

static void chat_session_init(ChatSession *self) {
    self->id = -1;
    self->pinned = 0;
    self->selected = FALSE;
    self->name = NULL;
}

ChatSession *chat_session_new(const char *name) {
    return g_object_new(CHAT_TYPE_SESSION, "name", name, NULL);
}

int chat_session_get_id(ChatSession *self) { g_return_val_if_fail(CHAT_IS_SESSION(self), -1); return self->id; }
void chat_session_set_id(ChatSession *self, int id) { g_return_if_fail(CHAT_IS_SESSION(self)); self->id = id; g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_ID]); }

int chat_session_get_pinned(ChatSession *self) { g_return_val_if_fail(CHAT_IS_SESSION(self), 0); return self->pinned; }
void chat_session_set_pinned(ChatSession *self, int pinned) { g_return_if_fail(CHAT_IS_SESSION(self)); self->pinned = pinned; g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_PINNED]); }

gboolean chat_session_get_selected(ChatSession *self) { g_return_val_if_fail(CHAT_IS_SESSION(self), FALSE); return self->selected; }
void chat_session_set_selected(ChatSession *self, gboolean selected) {
    g_return_if_fail(CHAT_IS_SESSION(self));
    if (self->selected == selected) return;
    self->selected = selected;
    g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_SELECTED]);
}

const char *chat_session_get_name(ChatSession *self) { g_return_val_if_fail(CHAT_IS_SESSION(self), NULL); return self->name; }
void chat_session_set_name(ChatSession *self, const char *name) {
    g_return_if_fail(CHAT_IS_SESSION(self));
    if (g_strcmp0(self->name, name) == 0) return;
    g_free(self->name);
    self->name = g_strdup(name);
    g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_NAME]);
}