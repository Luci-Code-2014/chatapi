#include "text_redraw.h"

static void redraw_widget_and_ancestors(GtkWidget *widget) {
    if (!widget) return;
    gtk_widget_queue_draw(widget);
    GtkWidget *parent = gtk_widget_get_parent(widget);
    if (parent) gtk_widget_queue_draw(parent);
    GtkRoot *root = gtk_widget_get_root(widget);
    if (root) gtk_widget_queue_draw(GTK_WIDGET(root));
}

static gboolean on_redraw_idle(gpointer user_data) {
    GtkWidget *widget = GTK_WIDGET(user_data);
    redraw_widget_and_ancestors(widget);
    g_object_unref(widget);
    return G_SOURCE_REMOVE;
}

static void on_text_changed(GObject *object, gpointer user_data) {
    (void)object;
    GtkWidget *widget = GTK_WIDGET(user_data);
    redraw_widget_and_ancestors(widget);
    g_idle_add(on_redraw_idle, g_object_ref(widget));
}

void text_redraw_connect_editable(GtkWidget *editable) {
    if (!editable) return;
    g_signal_connect(editable, "changed", G_CALLBACK(on_text_changed), editable);
}

void text_redraw_connect_text_view(GtkWidget *view) {
    if (!view || !GTK_IS_TEXT_VIEW(view)) return;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    g_signal_connect(buffer, "changed", G_CALLBACK(on_text_changed), view);
}
