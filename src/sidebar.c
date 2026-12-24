#include "sidebar.h"
#include "chat_session.h"
#include "db.h"
#include "i18n.h"
#include "chat_view.h"
#include "settings_window.h"
#include "text_redraw.h"

static void on_settings_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    GtkRoot *root = gtk_widget_get_root(sidebar);
    if (GTK_IS_WINDOW(root)) {
        settings_window_show(GTK_WINDOW(root));
    }
}

static void on_btn_pressed(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)gesture; (void)n_press; (void)x; (void)y;
    GtkWidget *btn = GTK_WIDGET(user_data);
    gtk_widget_add_css_class(btn, "pressed");
}

static void on_btn_released(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)gesture; (void)n_press; (void)x; (void)y;
    GtkWidget *btn = GTK_WIDGET(user_data);
    gtk_widget_remove_css_class(btn, "pressed");
}

ChatSession *sidebar_create_new_session(GtkWidget *sidebar) {
    if (!sidebar) return NULL;
    GListStore *store = g_object_get_data(G_OBJECT(sidebar), "store");
    sqlite3 *db = g_object_get_data(G_OBJECT(sidebar), "db");
    if (!store) return NULL;
    ChatSession *session = chat_session_new(i18n_get("new_session"));
    db_insert_session(db, session);
    g_list_store_insert(store, 0, session);
    GtkFilter *filter_unpinned = g_object_get_data(G_OBJECT(sidebar), "filter_unpinned");
    if (filter_unpinned) gtk_filter_changed(filter_unpinned, GTK_FILTER_CHANGE_DIFFERENT);
    GtkSingleSelection *sel_main = g_object_get_data(G_OBJECT(sidebar), "sel_main");
    GtkSingleSelection *sel_pinned = g_object_get_data(G_OBJECT(sidebar), "sel_pinned");
    if (sel_pinned) gtk_single_selection_set_selected(sel_pinned, GTK_INVALID_LIST_POSITION);
    if (sel_main) gtk_single_selection_set_selected(sel_main, 0);
    return session;
}

void sidebar_clear_selection(GtkWidget *sidebar) {
    if (!sidebar) return;
    GtkSingleSelection *sel_main = g_object_get_data(G_OBJECT(sidebar), "sel_main");
    GtkSingleSelection *sel_pinned = g_object_get_data(G_OBJECT(sidebar), "sel_pinned");
    if (sel_pinned) gtk_single_selection_set_selected(sel_pinned, GTK_INVALID_LIST_POSITION);
    if (sel_main) gtk_single_selection_set_selected(sel_main, GTK_INVALID_LIST_POSITION);
}

static void on_new_session_clicked(GtkWidget *button, gpointer user_data) {
    (void)button;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    if (chat_view_is_new_session()) {
        sidebar_clear_selection(sidebar);
        return;
    }
    sidebar_clear_selection(sidebar);
    chat_view_load_session(-1);
}

static gboolean reload_session_after_50ms(gpointer user_data) {
    int session_id = GPOINTER_TO_INT(user_data);
    if (session_id > 0 && chat_view_is_current_session(session_id)) {
        chat_view_load_session(session_id);
    }
    return G_SOURCE_REMOVE;
}

static void on_list_item_activated(GtkListView *list_view, guint position, gpointer user_data) {
    (void)user_data;
    GtkSelectionModel *model = gtk_list_view_get_model(GTK_LIST_VIEW(list_view));
    if (GTK_IS_SINGLE_SELECTION(model)) {
        gtk_single_selection_set_selected(GTK_SINGLE_SELECTION(model), position);
    }
    ChatSession *session = g_list_model_get_item(G_LIST_MODEL(model), position);
    if (session) {
        int session_id = chat_session_get_id(session);
        chat_view_load_session(session_id);
        if (session_id > 0) {
            g_timeout_add(50, reload_session_after_50ms, GINT_TO_POINTER(session_id));
        }
        g_object_unref(session);
    }
}

static void on_selection_changed(GtkSingleSelection *selection, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    guint selected = gtk_single_selection_get_selected(selection);
    
    if (selected != GTK_INVALID_LIST_POSITION) {
        GtkSingleSelection *sel_pinned = g_object_get_data(G_OBJECT(sidebar), "sel_pinned");
        GtkSingleSelection *sel_main = g_object_get_data(G_OBJECT(sidebar), "sel_main");
        
        if (selection == sel_pinned && sel_main) {
            gtk_single_selection_set_selected(sel_main, GTK_INVALID_LIST_POSITION);
        } else if (selection == sel_main && sel_pinned) {
            gtk_single_selection_set_selected(sel_pinned, GTK_INVALID_LIST_POSITION);
        }
    }
}

static gboolean custom_filter_func_pinned(gpointer item, gpointer user_data) {
    (void)user_data;
    ChatSession *session = CHAT_SESSION(item);
    return chat_session_get_pinned(session) == 1;
}

static gboolean custom_filter_func_unpinned(gpointer item, gpointer user_data) {
    (void)user_data;
    ChatSession *session = CHAT_SESSION(item);
    return chat_session_get_pinned(session) == 0;
}

typedef struct {
    sqlite3 *db;
    GListStore *store;
    ChatSession *session;
    GtkWidget *sidebar;
} MenuContext;

static void menu_context_free(gpointer data, GClosure *closure) {
    (void)closure;
    MenuContext *ctx = (MenuContext *)data;
    g_object_unref(ctx->store);
    g_object_unref(ctx->session);
    g_free(ctx);
}

static void on_menu_delete_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    MenuContext *ctx = (MenuContext *)user_data;
    int deleted_id = chat_session_get_id(ctx->session);
    gboolean was_current = chat_view_is_current_session(deleted_id);
    guint n_items = g_list_model_get_n_items(G_LIST_MODEL(ctx->store));
    for (guint i = 0; i < n_items; i++) {
        ChatSession *item = g_list_model_get_item(G_LIST_MODEL(ctx->store), i);
        if (item == ctx->session) {
            db_delete_session(ctx->db, ctx->session);
            g_list_store_remove(ctx->store, i);
            g_object_unref(item);
            break;
        }
        g_object_unref(item);
    }
    if (was_current) {
        chat_view_load_session(-1);
        sidebar_clear_selection(ctx->sidebar);
    }
}

static void on_menu_pin_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    MenuContext *ctx = (MenuContext *)user_data;
    int new_pinned = chat_session_get_pinned(ctx->session) == 1 ? 0 : 1;
    db_pin_session(ctx->db, ctx->session, new_pinned);
    chat_session_set_pinned(ctx->session, new_pinned);
    
    if (ctx->sidebar) {
        GtkFilter *filter_pinned = g_object_get_data(G_OBJECT(ctx->sidebar), "filter_pinned");
        GtkFilter *filter_unpinned = g_object_get_data(G_OBJECT(ctx->sidebar), "filter_unpinned");
        if (filter_pinned) gtk_filter_changed(filter_pinned, GTK_FILTER_CHANGE_DIFFERENT);
        if (filter_unpinned) gtk_filter_changed(filter_unpinned, GTK_FILTER_CHANGE_DIFFERENT);
    }
}

typedef struct {
    sqlite3 *db;
    GListStore *store;
    ChatSession *session;
} RenameContext;

static void rename_context_free(gpointer data, GClosure *closure) {
    (void)closure;
    RenameContext *ctx = (RenameContext *)data;
    g_object_unref(ctx->store);
    g_object_unref(ctx->session);
    g_free(ctx);
}

static void on_rename_activate(GtkEntry *entry, gpointer user_data) {
    RenameContext *ctx = (RenameContext *)user_data;
    const char *new_name = gtk_editable_get_text(GTK_EDITABLE(entry));
    if (new_name && *new_name) {
        chat_session_set_name(ctx->session, new_name);
        db_update_session_name(ctx->db, ctx->session);
    }
    GtkWidget *popover = gtk_widget_get_ancestor(GTK_WIDGET(entry), GTK_TYPE_POPOVER);
    if (popover) gtk_popover_popdown(GTK_POPOVER(popover));
}

static void on_rename_btn_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkEntry *entry = GTK_ENTRY(user_data);
    g_signal_emit_by_name(entry, "activate");
}

static void on_menu_rename_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *row_widget = GTK_WIDGET(user_data);
    GListStore *store = g_object_get_data(G_OBJECT(row_widget), "store");
    sqlite3 *db = g_object_get_data(G_OBJECT(row_widget), "db");
    ChatSession *session = g_object_get_data(G_OBJECT(row_widget), "session");
    GtkWidget *current_popover = gtk_widget_get_ancestor(GTK_WIDGET(btn), GTK_TYPE_POPOVER);
    if (current_popover) gtk_popover_popdown(GTK_POPOVER(current_popover));

    if (store && session && db) {
        GtkWidget *popover = gtk_popover_new();
        gtk_widget_set_parent(popover, row_widget);
        RenameContext *ctx = g_new0(RenameContext, 1);
        ctx->store = g_object_ref(store);
        ctx->db = db;
        ctx->session = g_object_ref(session);
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_margin_start(box, 10);
        gtk_widget_set_margin_end(box, 10);
        gtk_widget_set_margin_top(box, 10);
        gtk_widget_set_margin_bottom(box, 10);
        GtkWidget *entry = gtk_entry_new();
        text_redraw_connect_editable(entry);
        gtk_editable_set_text(GTK_EDITABLE(entry), chat_session_get_name(session));
        gtk_widget_set_hexpand(entry, TRUE);
        g_signal_connect_data(entry, "activate", G_CALLBACK(on_rename_activate), ctx, (GClosureNotify)rename_context_free, 0);
        GtkWidget *confirm_btn = gtk_button_new_with_label(i18n_get("rename_ok"));
        g_signal_connect(confirm_btn, "clicked", G_CALLBACK(on_rename_btn_clicked), entry);
        gtk_box_append(GTK_BOX(box), entry);
        gtk_box_append(GTK_BOX(box), confirm_btn);
        gtk_popover_set_child(GTK_POPOVER(popover), box);
        gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_RIGHT);
        gtk_popover_popup(GTK_POPOVER(popover));
    }
}

static GtkWidget *create_context_menu(GListStore *store, sqlite3 *db, ChatSession *session, GtkWidget *row_widget, GtkWidget *sidebar) {
    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(box, 2);
    gtk_widget_set_margin_end(box, 2);
    gtk_widget_set_margin_top(box, 2);
    gtk_widget_set_margin_bottom(box, 2);

    MenuContext *ctx_del = g_new0(MenuContext, 1);
    ctx_del->store = g_object_ref(store);
    ctx_del->db = db;
    ctx_del->session = g_object_ref(session);
    ctx_del->sidebar = sidebar;
    GtkWidget *delete_btn = gtk_button_new_with_label(i18n_get("delete"));
    gtk_widget_add_css_class(delete_btn, "menu-item-delete");
    gtk_widget_add_css_class(delete_btn, "flat");
    g_signal_connect_data(delete_btn, "clicked", G_CALLBACK(on_menu_delete_clicked), ctx_del, (GClosureNotify)menu_context_free, 0);

    MenuContext *ctx_pin = g_new0(MenuContext, 1);
    ctx_pin->store = g_object_ref(store);
    ctx_pin->db = db;
    ctx_pin->session = g_object_ref(session);
    ctx_pin->sidebar = sidebar;
    const char *pin_text = chat_session_get_pinned(session) == 1 ? i18n_get("unpin") : i18n_get("pin_top");
    GtkWidget *pin_btn = gtk_button_new_with_label(pin_text);
    gtk_widget_add_css_class(pin_btn, "menu-item");
    gtk_widget_add_css_class(pin_btn, "flat");
    g_signal_connect_data(pin_btn, "clicked", G_CALLBACK(on_menu_pin_clicked), ctx_pin, (GClosureNotify)menu_context_free, 0);

    GtkWidget *rename_btn = gtk_button_new_with_label(i18n_get("rename"));
    gtk_widget_add_css_class(rename_btn, "menu-item");
    gtk_widget_add_css_class(rename_btn, "flat");
    g_signal_connect(rename_btn, "clicked", G_CALLBACK(on_menu_rename_clicked), row_widget);

    gtk_box_append(GTK_BOX(box), delete_btn);
    gtk_box_append(GTK_BOX(box), rename_btn);
    gtk_box_append(GTK_BOX(box), pin_btn);
    gtk_popover_set_child(GTK_POPOVER(popover), box);
    return popover;
}

static void on_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)gesture; (void)n_press;
    GtkWidget *row_widget = GTK_WIDGET(user_data);
    GtkWidget *sidebar = g_object_get_data(G_OBJECT(row_widget), "sidebar");
    
    if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "multiselect"))) return;

    GListStore *store = g_object_get_data(G_OBJECT(row_widget), "store");
    sqlite3 *db = g_object_get_data(G_OBJECT(row_widget), "db");
    ChatSession *session = g_object_get_data(G_OBJECT(row_widget), "session");
    
    if (!store || !session || !db) return;
    GtkWidget *popover = create_context_menu(store, db, session, row_widget, sidebar);
    gtk_widget_set_parent(popover, row_widget);
    GdkRectangle rect = { (int)x, (int)y, 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_RIGHT);
    gtk_popover_popup(GTK_POPOVER(popover));
}

static void on_session_name_changed(GObject *object, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    ChatSession *session = CHAT_SESSION(object);
    GtkLabel *label = GTK_LABEL(user_data);
    gtk_label_set_text(label, chat_session_get_name(session));
}

static void on_session_selected_changed(GObject *object, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    ChatSession *session = CHAT_SESSION(object);
    GtkCheckButton *check = GTK_CHECK_BUTTON(user_data);
    gtk_check_button_set_active(check, chat_session_get_selected(session));
}

static void on_check_toggled(GtkCheckButton *check, gpointer user_data) {
    ChatSession *session = CHAT_SESSION(user_data);
    chat_session_set_selected(session, gtk_check_button_get_active(check));
}

static void on_item_left_pressed(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)n_press; (void)x; (void)y;
    GtkWidget *hbox = GTK_WIDGET(user_data);
    GtkWidget *sidebar = g_object_get_data(G_OBJECT(hbox), "sidebar");
    
    if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "multiselect"))) {
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        ChatSession *session = g_object_get_data(G_OBJECT(hbox), "session");
        gboolean current_sel = chat_session_get_selected(session);
        gboolean drag_mode = !current_sel;
        
        g_object_set_data(G_OBJECT(sidebar), "drag_mode", GINT_TO_POINTER(drag_mode));
        g_object_set_data(G_OBJECT(sidebar), "is_dragging", GINT_TO_POINTER(TRUE));
        
        chat_session_set_selected(session, drag_mode);
    }
}

static void on_sidebar_motion(GtkEventControllerMotion *controller, double x, double y, gpointer user_data) {
    (void)controller;
    GtkWidget *sidebar = GTK_WIDGET(user_data);

    if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "multiselect")) &&
        GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "is_dragging"))) {
        
        GtkWidget *picked = gtk_widget_pick(sidebar, x, y, GTK_PICK_DEFAULT);
        if (picked) {
            GtkWidget *hbox = picked;
            while (hbox && !g_object_get_data(G_OBJECT(hbox), "session")) {
                hbox = gtk_widget_get_parent(hbox);
            }
            if (hbox) {
                ChatSession *session = g_object_get_data(G_OBJECT(hbox), "session");
                gboolean drag_mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "drag_mode"));
                if (chat_session_get_selected(session) != drag_mode) {
                    chat_session_set_selected(session, drag_mode);
                }
            }
        }
    }
}

static void on_sidebar_released(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)gesture; (void)n_press; (void)x; (void)y;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    g_object_set_data(G_OBJECT(sidebar), "is_dragging", GINT_TO_POINTER(FALSE));
}

static void setup_common_item(GtkListItem *list_item, GtkWidget *hbox, GtkWidget *check, GtkWidget *label) {
    gtk_widget_set_margin_top(hbox, 8);
    gtk_widget_set_margin_bottom(hbox, 8);
    gtk_widget_set_hexpand(hbox, TRUE);
    gtk_widget_set_halign(hbox, GTK_ALIGN_FILL);
    gtk_widget_set_can_target(hbox, TRUE);
    
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_widget_set_hexpand(label, TRUE);
    
    gtk_box_append(GTK_BOX(hbox), check);
    gtk_box_append(GTK_BOX(hbox), label);
    
    GtkGesture *right_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right_click), GDK_BUTTON_SECONDARY);
    g_signal_connect(right_click, "pressed", G_CALLBACK(on_right_click), hbox);
    gtk_widget_add_controller(hbox, GTK_EVENT_CONTROLLER(right_click));

    GtkGesture *left_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(left_click), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(left_click), GTK_PHASE_CAPTURE);
    g_signal_connect(left_click, "pressed", G_CALLBACK(on_item_left_pressed), hbox);
    gtk_widget_add_controller(hbox, GTK_EVENT_CONTROLLER(left_click));

    gtk_list_item_set_child(list_item, hbox);
}

static void on_factory_setup_pinned(GtkSignalListItemFactory *factory, GtkListItem *list_item, gpointer user_data) {
    (void)factory; (void)user_data;
    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *check = gtk_check_button_new();
    GtkWidget *label = gtk_label_new(NULL);
    gtk_widget_set_margin_start(label, 14);
    gtk_widget_set_margin_end(label, 10);
    gtk_widget_add_css_class(check, "multi-check");
    setup_common_item(list_item, hbox, check, label);
}

static void on_factory_setup_main(GtkSignalListItemFactory *factory, GtkListItem *list_item, gpointer user_data) {
    (void)factory; (void)user_data;
    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *check = gtk_check_button_new();
    GtkWidget *label = gtk_label_new(NULL);
    gtk_widget_set_margin_start(label, 2);
    gtk_widget_set_margin_end(label, 10);
    gtk_widget_add_css_class(check, "multi-check");
    setup_common_item(list_item, hbox, check, label);
}

static void on_factory_bind(GtkSignalListItemFactory *factory, GtkListItem *list_item, gpointer user_data) {
    (void)factory;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    GListStore *store = g_object_get_data(G_OBJECT(sidebar), "store");
    sqlite3 *db = g_object_get_data(G_OBJECT(sidebar), "db");
    GtkWidget *hbox = gtk_list_item_get_child(list_item);
    GtkWidget *check = gtk_widget_get_first_child(hbox);
    GtkWidget *label = gtk_widget_get_next_sibling(check);
    ChatSession *session = gtk_list_item_get_item(list_item);
    
    g_object_set_data(G_OBJECT(hbox), "store", store);
    g_object_set_data(G_OBJECT(hbox), "db", db);
    g_object_set_data(G_OBJECT(hbox), "session", session);
    g_object_set_data(G_OBJECT(hbox), "sidebar", sidebar);
    
    gtk_label_set_text(GTK_LABEL(label), chat_session_get_name(session));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(check), chat_session_get_selected(session));
    
    gulong h1 = g_signal_connect(session, "notify::name", G_CALLBACK(on_session_name_changed), label);
    g_object_set_data(G_OBJECT(hbox), "name_handler_id", GSIZE_TO_POINTER(h1));
    
    gulong h2 = g_signal_connect(session, "notify::selected", G_CALLBACK(on_session_selected_changed), check);
    g_object_set_data(G_OBJECT(hbox), "sel_handler_id", GSIZE_TO_POINTER(h2));
    
    gulong h3 = g_signal_connect(check, "toggled", G_CALLBACK(on_check_toggled), session);
    g_object_set_data(G_OBJECT(check), "toggled_handler_id", GSIZE_TO_POINTER(h3));
}

static void on_factory_unbind(GtkSignalListItemFactory *factory, GtkListItem *list_item, gpointer user_data) {
    (void)factory; (void)user_data;
    GtkWidget *hbox = gtk_list_item_get_child(list_item);
    GtkWidget *check = gtk_widget_get_first_child(hbox);
    ChatSession *session = gtk_list_item_get_item(list_item);
    
    gulong h1 = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(hbox), "name_handler_id"));
    if (h1) g_signal_handler_disconnect(session, h1);
    g_object_set_data(G_OBJECT(hbox), "name_handler_id", NULL);
    
    gulong h2 = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(hbox), "sel_handler_id"));
    if (h2) g_signal_handler_disconnect(session, h2);
    g_object_set_data(G_OBJECT(hbox), "sel_handler_id", NULL);
    
    gulong h3 = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(check), "toggled_handler_id"));
    if (h3) g_signal_handler_disconnect(check, h3);
    g_object_set_data(G_OBJECT(check), "toggled_handler_id", NULL);

    g_object_set_data(G_OBJECT(hbox), "store", NULL);
    g_object_set_data(G_OBJECT(hbox), "db", NULL);
    g_object_set_data(G_OBJECT(hbox), "session", NULL);
    g_object_set_data(G_OBJECT(hbox), "sidebar", NULL);
}

static void on_toggle_pinned_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkRevealer *revealer = GTK_REVEALER(user_data);
    gboolean revealed = gtk_revealer_get_reveal_child(revealer);
    gtk_revealer_set_reveal_child(revealer, !revealed);
}

static void update_pinned_area_visibility(GtkFilterListModel *model, guint position, guint removed, guint added, gpointer user_data) {
    (void)position; (void)removed; (void)added;
    GtkWidget *pinned_container = GTK_WIDGET(user_data);
    guint n_items = g_list_model_get_n_items(G_LIST_MODEL(model));
    gtk_widget_set_visible(pinned_container, n_items > 0);
}

static void refresh_all_items(GtkWidget *sidebar) {
    GListStore *store = g_object_get_data(G_OBJECT(sidebar), "store");
    guint n = g_list_model_get_n_items(G_LIST_MODEL(store));
    for (guint i = 0; i < n; i++) {
        ChatSession *s = g_list_model_get_item(G_LIST_MODEL(store), i);
        g_object_notify(G_OBJECT(s), "selected");
        g_object_unref(s);
    }
}

static void on_multiselect_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    gboolean mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sidebar), "multiselect"));
    
    mode = !mode;
    g_object_set_data(G_OBJECT(sidebar), "multiselect", GINT_TO_POINTER(mode));
    g_object_set_data(G_OBJECT(sidebar), "is_dragging", GINT_TO_POINTER(FALSE));
    
    if (mode) {
        gtk_widget_add_css_class(sidebar, "multiselect");
        gtk_widget_set_visible(g_object_get_data(G_OBJECT(sidebar), "bottom_bar"), TRUE);
    } else {
        gtk_widget_remove_css_class(sidebar, "multiselect");
        gtk_widget_set_visible(g_object_get_data(G_OBJECT(sidebar), "bottom_bar"), FALSE);
        GListStore *store = g_object_get_data(G_OBJECT(sidebar), "store");
        guint n = g_list_model_get_n_items(G_LIST_MODEL(store));
        for (guint i = 0; i < n; i++) {
            ChatSession *s = g_list_model_get_item(G_LIST_MODEL(store), i);
            chat_session_set_selected(s, FALSE);
            g_object_unref(s);
        }
    }
    refresh_all_items(sidebar);
}

static void on_cancel_multiselect(GtkButton *btn, gpointer user_data) {
    (void)btn;
    on_multiselect_clicked(NULL, user_data);
}

static void on_batch_delete(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *sidebar = GTK_WIDGET(user_data);
    GListStore *store = g_object_get_data(G_OBJECT(sidebar), "store");
    sqlite3 *db = g_object_get_data(G_OBJECT(sidebar), "db");
    gboolean deleted_current = FALSE;

    for (gint i = (gint)g_list_model_get_n_items(G_LIST_MODEL(store)) - 1; i >= 0; i--) {
        ChatSession *s = g_list_model_get_item(G_LIST_MODEL(store), i);
        if (chat_session_get_selected(s)) {
            if (chat_view_is_current_session(chat_session_get_id(s))) {
                deleted_current = TRUE;
            }
            db_delete_session(db, s);
            g_list_store_remove(store, i);
        }
        g_object_unref(s);
    }
    if (deleted_current) {
        chat_view_load_session(-1);
        sidebar_clear_selection(sidebar);
    }
    on_multiselect_clicked(NULL, sidebar);
}

GtkWidget *sidebar_new(GListStore *session_store, sqlite3 *db) {
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(sidebar, TRUE);
    gtk_widget_add_css_class(sidebar, "sidebar");
    g_object_set_data(G_OBJECT(sidebar), "store", session_store);
    g_object_set_data(G_OBJECT(sidebar), "db", db);
    g_object_set_data(G_OBJECT(sidebar), "multiselect", GINT_TO_POINTER(0));
    g_object_set_data(G_OBJECT(sidebar), "is_dragging", GINT_TO_POINTER(0));
    
    GtkWidget *top_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_margin_start(top_bar, 10);
    gtk_widget_set_margin_end(top_bar, 10);
    gtk_widget_set_margin_top(top_bar, 10);
    
    char *new_label = g_strdup_printf("+ %s", i18n_get("new_session"));
    GtkWidget *new_btn = gtk_button_new_with_label(new_label);
    g_free(new_label);
    gtk_widget_set_hexpand(new_btn, TRUE);
    gtk_widget_set_halign(new_btn, GTK_ALIGN_FILL);
    gtk_widget_add_css_class(new_btn, "new-session-btn");
    gtk_widget_add_css_class(new_btn, "flat");
    g_signal_connect(new_btn, "clicked", G_CALLBACK(on_new_session_clicked), sidebar);
    
    GtkGesture *gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gesture), GTK_PHASE_CAPTURE);
    g_signal_connect(gesture, "pressed", G_CALLBACK(on_btn_pressed), new_btn);
    g_signal_connect(gesture, "released", G_CALLBACK(on_btn_released), new_btn);
    gtk_widget_add_controller(new_btn, GTK_EVENT_CONTROLLER(gesture));
    
    GtkWidget *multi_btn = gtk_button_new_with_label("✓");
    gtk_widget_add_css_class(multi_btn, "new-session-btn");
    gtk_widget_add_css_class(multi_btn, "flat");
    g_signal_connect(multi_btn, "clicked", G_CALLBACK(on_multiselect_clicked), sidebar);

    GtkGesture *multi_gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(multi_gesture), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(multi_gesture), GTK_PHASE_CAPTURE);
    g_signal_connect(multi_gesture, "pressed", G_CALLBACK(on_btn_pressed), multi_btn);
    g_signal_connect(multi_gesture, "released", G_CALLBACK(on_btn_released), multi_btn);
    gtk_widget_add_controller(multi_btn, GTK_EVENT_CONTROLLER(multi_gesture));
    
    gtk_box_append(GTK_BOX(top_bar), new_btn);
    gtk_box_append(GTK_BOX(top_bar), multi_btn);
    
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(line, -1, 1);
    gtk_widget_set_margin_top(line, 10);
    gtk_widget_set_hexpand(line, TRUE);
    gtk_widget_add_css_class(line, "separator-line");
    
    GtkWidget *bottom_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_margin_start(bottom_bar, 10);
    gtk_widget_set_margin_end(bottom_bar, 10);
    gtk_widget_set_margin_top(bottom_bar, 10);
    gtk_widget_set_margin_bottom(bottom_bar, 10);
    gtk_widget_add_css_class(bottom_bar, "bottom-bar");
    gtk_widget_set_visible(bottom_bar, FALSE);
    g_object_set_data(G_OBJECT(sidebar), "bottom_bar", bottom_bar);
    
    GtkWidget *cancel_btn = gtk_button_new_with_label(i18n_get("cancel"));
    gtk_widget_set_hexpand(cancel_btn, TRUE);
    gtk_widget_add_css_class(cancel_btn, "flat");
    g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_cancel_multiselect), sidebar);
    
    GtkWidget *delete_btn = gtk_button_new_with_label(i18n_get("delete"));
    gtk_widget_set_hexpand(delete_btn, TRUE);
    gtk_widget_add_css_class(delete_btn, "flat");
    gtk_widget_add_css_class(delete_btn, "menu-item-delete");
    g_signal_connect(delete_btn, "clicked", G_CALLBACK(on_batch_delete), sidebar);
    
    gtk_box_append(GTK_BOX(bottom_bar), cancel_btn);
    gtk_box_append(GTK_BOX(bottom_bar), delete_btn);

    GtkListItemFactory *factory_pinned = gtk_signal_list_item_factory_new();
    g_signal_connect(factory_pinned, "setup", G_CALLBACK(on_factory_setup_pinned), sidebar);
    g_signal_connect(factory_pinned, "bind", G_CALLBACK(on_factory_bind), sidebar);
    g_signal_connect(factory_pinned, "unbind", G_CALLBACK(on_factory_unbind), sidebar);

    GtkListItemFactory *factory_main = gtk_signal_list_item_factory_new();
    g_signal_connect(factory_main, "setup", G_CALLBACK(on_factory_setup_main), sidebar);
    g_signal_connect(factory_main, "bind", G_CALLBACK(on_factory_bind), sidebar);
    g_signal_connect(factory_main, "unbind", G_CALLBACK(on_factory_unbind), sidebar);
    
    GtkFilter *filter_pinned = GTK_FILTER(gtk_custom_filter_new(custom_filter_func_pinned, NULL, NULL));
    GtkFilter *filter_unpinned = GTK_FILTER(gtk_custom_filter_new(custom_filter_func_unpinned, NULL, NULL));
    g_object_set_data_full(G_OBJECT(sidebar), "filter_pinned", g_object_ref(filter_pinned), g_object_unref);
    g_object_set_data_full(G_OBJECT(sidebar), "filter_unpinned", g_object_ref(filter_unpinned), g_object_unref);
    
    GtkFilterListModel *pinned_model = gtk_filter_list_model_new(G_LIST_MODEL(session_store), filter_pinned);
    GtkFilterListModel *unpinned_model = gtk_filter_list_model_new(G_LIST_MODEL(session_store), filter_unpinned);
    g_object_set_data_full(G_OBJECT(sidebar), "pinned_model", g_object_ref(pinned_model), g_object_unref);
    g_object_set_data_full(G_OBJECT(sidebar), "unpinned_model", g_object_ref(unpinned_model), g_object_unref);
    
    GtkWidget *pinned_container = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    char *toggle_label = g_strdup_printf("▼ %s", i18n_get("pin_top"));
    GtkWidget *toggle_btn = gtk_button_new_with_label(toggle_label);
    g_free(toggle_label);
    gtk_widget_add_css_class(toggle_btn, "flat");
    gtk_widget_add_css_class(toggle_btn, "toggle-pinned-btn");
    gtk_widget_set_halign(toggle_btn, GTK_ALIGN_START);
    
    GtkWidget *revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), 200);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), TRUE);
    
    GtkSingleSelection *sel_pinned = gtk_single_selection_new(G_LIST_MODEL(pinned_model));
    gtk_single_selection_set_autoselect(sel_pinned, FALSE);
    gtk_single_selection_set_can_unselect(sel_pinned, TRUE);
    gtk_single_selection_set_selected(sel_pinned, GTK_INVALID_LIST_POSITION);
    g_object_set_data(G_OBJECT(sidebar), "sel_pinned", sel_pinned);
    g_signal_connect(sel_pinned, "notify::selected", G_CALLBACK(on_selection_changed), sidebar);

    GtkWidget *pinned_list_view = gtk_list_view_new(GTK_SELECTION_MODEL(sel_pinned), factory_pinned);
    gtk_list_view_set_single_click_activate(GTK_LIST_VIEW(pinned_list_view), TRUE);
    gtk_widget_add_css_class(pinned_list_view, "conv-list");
    gtk_widget_set_vexpand(pinned_list_view, FALSE);
    gtk_revealer_set_child(GTK_REVEALER(revealer), pinned_list_view);
    g_signal_connect(toggle_btn, "clicked", G_CALLBACK(on_toggle_pinned_clicked), revealer);
    
    gtk_box_append(GTK_BOX(pinned_container), toggle_btn);
    gtk_box_append(GTK_BOX(pinned_container), revealer);
    gtk_widget_set_visible(pinned_container, g_list_model_get_n_items(G_LIST_MODEL(pinned_model)) > 0);
    g_signal_connect(pinned_model, "items-changed", G_CALLBACK(update_pinned_area_visibility), pinned_container);
    
    GtkSingleSelection *sel_main = gtk_single_selection_new(G_LIST_MODEL(unpinned_model));
    gtk_single_selection_set_autoselect(sel_main, FALSE);
    gtk_single_selection_set_can_unselect(sel_main, TRUE);
    gtk_single_selection_set_selected(sel_main, GTK_INVALID_LIST_POSITION);
    g_object_set_data(G_OBJECT(sidebar), "sel_main", sel_main);
    g_signal_connect(sel_main, "notify::selected", G_CALLBACK(on_selection_changed), sidebar);

    GtkWidget *main_list_view = gtk_list_view_new(GTK_SELECTION_MODEL(sel_main), factory_main);
    gtk_list_view_set_single_click_activate(GTK_LIST_VIEW(main_list_view), TRUE);
    gtk_widget_add_css_class(main_list_view, "conv-list");
    gtk_widget_set_vexpand(main_list_view, TRUE);
    
    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), main_list_view);
    gtk_widget_set_vexpand(scrolled, TRUE);
    
    g_signal_connect(main_list_view, "activate", G_CALLBACK(on_list_item_activated), NULL);
    g_signal_connect(pinned_list_view, "activate", G_CALLBACK(on_list_item_activated), NULL);
    
    gtk_box_append(GTK_BOX(sidebar), top_bar);
    gtk_box_append(GTK_BOX(sidebar), line);
    gtk_box_append(GTK_BOX(sidebar), pinned_container);
    gtk_box_append(GTK_BOX(sidebar), scrolled);
    gtk_box_append(GTK_BOX(sidebar), bottom_bar);

    GtkWidget *settings_line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(settings_line, -1, 1);
    gtk_widget_add_css_class(settings_line, "separator-line");

    GtkWidget *settings_btn = gtk_button_new_with_label(i18n_get("settings"));
    gtk_widget_set_margin_start(settings_btn, 10);
    gtk_widget_set_margin_end(settings_btn, 10);
    gtk_widget_set_margin_top(settings_btn, 10);
    gtk_widget_set_margin_bottom(settings_btn, 10);
    gtk_widget_add_css_class(settings_btn, "new-session-btn");
    gtk_widget_add_css_class(settings_btn, "flat");
    
    g_signal_connect(settings_btn, "clicked", G_CALLBACK(on_settings_clicked), sidebar);

    GtkGesture *settings_gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(settings_gesture), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(settings_gesture), GTK_PHASE_CAPTURE);
    g_signal_connect(settings_gesture, "pressed", G_CALLBACK(on_btn_pressed), settings_btn);
    g_signal_connect(settings_gesture, "released", G_CALLBACK(on_btn_released), settings_btn);
    gtk_widget_add_controller(settings_btn, GTK_EVENT_CONTROLLER(settings_gesture));

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "motion", G_CALLBACK(on_sidebar_motion), sidebar);
    gtk_widget_add_controller(sidebar, motion);

    GtkGesture *sidebar_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(sidebar_click), GDK_BUTTON_PRIMARY);
    g_signal_connect(sidebar_click, "released", G_CALLBACK(on_sidebar_released), sidebar);
    gtk_widget_add_controller(sidebar, GTK_EVENT_CONTROLLER(sidebar_click));

    gtk_box_append(GTK_BOX(sidebar), settings_line);
    gtk_box_append(GTK_BOX(sidebar), settings_btn);

    return sidebar;
}