#include "markdown.h"
#include "syntax_highlight.h"
#include <md4c.h>
#include <string.h>

typedef struct {
    gboolean ordered;
    int next_number;
} MdListState;

typedef struct {
    GtkWidget *root;
    GPtrArray *parent_stack;
    GString *inline_markup;
    GString *code_buf;
    gboolean in_code_block;
    char *code_lang;
    int heading_level;
    GArray *list_stack;
    gboolean in_table_cell;
    gboolean table_header_cell;
    GtkWidget *table_grid;
    int table_row;
    int table_col;
} MdCtx;

static GtkWidget *current_parent(MdCtx *ctx) {
    guint n = ctx->parent_stack->len;
    if (n == 0) return ctx->root;
    return g_ptr_array_index(ctx->parent_stack, n - 1);
}

static void push_parent(MdCtx *ctx, GtkWidget *widget) {
    g_ptr_array_add(ctx->parent_stack, widget);
}

static void pop_parent(MdCtx *ctx) {
    if (ctx->parent_stack->len > 0) {
        g_ptr_array_set_size(ctx->parent_stack, ctx->parent_stack->len - 1);
    }
}

static char *attribute_to_string(const MD_ATTRIBUTE *attr) {
    if (!attr || !attr->text) return g_strdup("");
    return g_strndup(attr->text, attr->size);
}

static void append_escaped(GString *out, const char *text, gsize len) {
    char *tmp = g_strndup(text, len);
    char *escaped = g_markup_escape_text(tmp, -1);
    g_string_append(out, escaped);
    g_free(escaped);
    g_free(tmp);
}

static void append_entity(GString *out, const char *text, gsize len) {
    if (len == 5 && strncmp(text, "&amp;", 5) == 0) {
        g_string_append(out, "&amp;");
    } else if (len == 4 && strncmp(text, "&lt;", 4) == 0) {
        g_string_append(out, "&lt;");
    } else if (len == 4 && strncmp(text, "&gt;", 4) == 0) {
        g_string_append(out, "&gt;");
    } else if (len == 6 && strncmp(text, "&quot;", 6) == 0) {
        g_string_append(out, "&quot;");
    } else if (len == 5 && strncmp(text, "&nbsp;", 5) == 0) {
        g_string_append(out, "\xC2\xA0");
    } else {
        append_escaped(out, text, len);
    }
}

static GtkWidget *create_markup_label(const char *markup, const char *css_class) {
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(label), markup);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 60);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    if (css_class) gtk_widget_add_css_class(label, css_class);
    return label;
}

static void flush_inline(MdCtx *ctx) {
    if (ctx->inline_markup->len == 0) return;

    char *text = g_strdup(ctx->inline_markup->str);
    g_strstrip(text);
    g_string_truncate(ctx->inline_markup, 0);
    if (!*text) {
        g_free(text);
        return;
    }

    char *markup = NULL;
    const char *css_class = "md-paragraph";
    switch (ctx->heading_level) {
        case 1:
            markup = g_strdup_printf("<big><big><big><b>%s</b></big></big></big>", text);
            css_class = "md-heading md-h1";
            break;
        case 2:
            markup = g_strdup_printf("<big><big><b>%s</b></big></big>", text);
            css_class = "md-heading md-h2";
            break;
        case 3:
            markup = g_strdup_printf("<big><b>%s</b></big>", text);
            css_class = "md-heading md-h3";
            break;
        case 4:
            markup = g_strdup_printf("<b>%s</b>", text);
            css_class = "md-heading md-h4";
            break;
        case 5:
            markup = g_strdup_printf("<small><b>%s</b></small>", text);
            css_class = "md-heading md-h5";
            break;
        case 6:
            markup = g_strdup_printf("<small><b>%s</b></small>", text);
            css_class = "md-heading md-h6";
            break;
        default:
            markup = g_strdup(text);
            break;
    }

    GtkWidget *label = create_markup_label(markup, css_class);
    gtk_box_append(GTK_BOX(current_parent(ctx)), label);
    g_free(markup);
    g_free(text);
}

static void flush_table_cell(MdCtx *ctx) {
    char *text = g_strdup(ctx->inline_markup->str);
    g_strstrip(text);
    g_string_truncate(ctx->inline_markup, 0);

    const char *markup = *text ? text : "";
    GtkWidget *label = create_markup_label(markup, "md-table-cell");
    if (ctx->table_header_cell) gtk_widget_add_css_class(label, "md-table-header");
    gtk_label_set_max_width_chars(GTK_LABEL(label), 28);
    gtk_widget_set_hexpand(label, TRUE);

    if (ctx->table_grid) {
        gtk_grid_attach(GTK_GRID(ctx->table_grid), label, ctx->table_col, ctx->table_row, 1, 1);
        ctx->table_col++;
    } else {
        gtk_box_append(GTK_BOX(current_parent(ctx)), label);
    }
    g_free(text);
}

static GtkWidget *create_code_block(const char *code, const char *lang) {
    GtkWidget *frame = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(frame, "md-code-block");

    if (lang && *lang) {
        GtkWidget *lang_label = gtk_label_new(lang);
        gtk_label_set_xalign(GTK_LABEL(lang_label), 0.0f);
        gtk_widget_set_halign(lang_label, GTK_ALIGN_START);
        gtk_widget_add_css_class(lang_label, "md-code-lang");
        gtk_box_append(GTK_BOX(frame), lang_label);
    }

    GtkWidget *label = gtk_label_new(code ? code : "");
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_widget_set_halign(label, GTK_ALIGN_START);

    PangoAttrList *attrs = syntax_highlight_attributes(code ? code : "", lang);
    if (attrs) {
        gtk_label_set_attributes(GTK_LABEL(label), attrs);
        pango_attr_list_unref(attrs);
    }

    gtk_box_append(GTK_BOX(frame), label);
    return frame;
}

static int on_enter_block(MD_BLOCKTYPE type, void *detail, void *userdata) {
    MdCtx *ctx = (MdCtx *)userdata;

    switch (type) {
        case MD_BLOCK_DOC:
            break;
        case MD_BLOCK_P:
            flush_inline(ctx);
            break;
        case MD_BLOCK_H: {
            const MD_BLOCK_H_DETAIL *hd = (const MD_BLOCK_H_DETAIL *)detail;
            flush_inline(ctx);
            ctx->heading_level = hd ? (int)hd->level : 1;
            break;
        }
        case MD_BLOCK_CODE: {
            const MD_BLOCK_CODE_DETAIL *cd = (const MD_BLOCK_CODE_DETAIL *)detail;
            flush_inline(ctx);
            ctx->in_code_block = TRUE;
            g_string_truncate(ctx->code_buf, 0);
            g_free(ctx->code_lang);
            ctx->code_lang = cd ? attribute_to_string(&cd->lang) : g_strdup("");
            char *trimmed = g_strstrip(ctx->code_lang);
            if (trimmed != ctx->code_lang) {
                char *copy = g_strdup(trimmed);
                g_free(ctx->code_lang);
                ctx->code_lang = copy;
            }
            break;
        }
        case MD_BLOCK_QUOTE: {
            flush_inline(ctx);
            GtkWidget *quote = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
            gtk_widget_add_css_class(quote, "md-blockquote");
            gtk_box_append(GTK_BOX(current_parent(ctx)), quote);
            push_parent(ctx, quote);
            break;
        }
        case MD_BLOCK_UL:
        case MD_BLOCK_OL: {
            flush_inline(ctx);
            MdListState state;
            state.ordered = (type == MD_BLOCK_OL);
            if (state.ordered) {
                const MD_BLOCK_OL_DETAIL *od = (const MD_BLOCK_OL_DETAIL *)detail;
                state.next_number = od ? (int)od->start : 1;
            } else {
                state.next_number = 0;
            }
            g_array_append_val(ctx->list_stack, state);

            GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            gtk_widget_add_css_class(list, "md-list");
            gtk_box_append(GTK_BOX(current_parent(ctx)), list);
            push_parent(ctx, list);
            break;
        }
        case MD_BLOCK_LI: {
            flush_inline(ctx);
            const MD_BLOCK_LI_DETAIL *ld = (const MD_BLOCK_LI_DETAIL *)detail;
            char *marker_text = NULL;
            if (ld && ld->is_task) {
                marker_text = g_strdup(ld->task_mark == ' ' ? "☐" : "☑");
            } else if (ctx->list_stack->len > 0) {
                MdListState *state = &g_array_index(ctx->list_stack, MdListState, ctx->list_stack->len - 1);
                if (state->ordered) {
                    marker_text = g_strdup_printf("%d.", state->next_number++);
                } else {
                    marker_text = g_strdup("•");
                }
            } else {
                marker_text = g_strdup("•");
            }

            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            gtk_widget_add_css_class(row, "md-list-item-row");
            GtkWidget *marker = gtk_label_new(marker_text);
            g_free(marker_text);
            gtk_label_set_xalign(GTK_LABEL(marker), 0.0f);
            gtk_widget_set_valign(marker, GTK_ALIGN_START);
            gtk_widget_add_css_class(marker, "md-marker");

            GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            gtk_widget_set_hexpand(content, TRUE);
            gtk_widget_add_css_class(content, "md-list-item");
            gtk_box_append(GTK_BOX(row), marker);
            gtk_box_append(GTK_BOX(row), content);
            gtk_box_append(GTK_BOX(current_parent(ctx)), row);
            push_parent(ctx, content);
            break;
        }
        case MD_BLOCK_HR: {
            flush_inline(ctx);
            GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
            gtk_widget_add_css_class(sep, "md-hr");
            gtk_box_append(GTK_BOX(current_parent(ctx)), sep);
            break;
        }
        case MD_BLOCK_TABLE: {
            flush_inline(ctx);
            GtkWidget *grid = gtk_grid_new();
            gtk_grid_set_column_spacing(GTK_GRID(grid), 1);
            gtk_grid_set_row_spacing(GTK_GRID(grid), 1);
            gtk_widget_add_css_class(grid, "md-table");
            gtk_box_append(GTK_BOX(current_parent(ctx)), grid);
            ctx->table_grid = grid;
            ctx->table_row = 0;
            ctx->table_col = 0;
            break;
        }
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
            break;
        case MD_BLOCK_TR:
            ctx->table_col = 0;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            ctx->in_table_cell = TRUE;
            ctx->table_header_cell = (type == MD_BLOCK_TH);
            g_string_truncate(ctx->inline_markup, 0);
            break;
        default:
            break;
    }
    return 0;
}

static int on_leave_block(MD_BLOCKTYPE type, void *detail, void *userdata) {
    (void)detail;
    MdCtx *ctx = (MdCtx *)userdata;

    switch (type) {
        case MD_BLOCK_P:
            flush_inline(ctx);
            break;
        case MD_BLOCK_H:
            flush_inline(ctx);
            ctx->heading_level = 0;
            break;
        case MD_BLOCK_CODE:
            while (ctx->code_buf->len > 0 && ctx->code_buf->str[ctx->code_buf->len - 1] == '\n') {
                g_string_truncate(ctx->code_buf, ctx->code_buf->len - 1);
            }
            gtk_box_append(GTK_BOX(current_parent(ctx)),
                           create_code_block(ctx->code_buf->str, ctx->code_lang));
            ctx->in_code_block = FALSE;
            g_string_truncate(ctx->code_buf, 0);
            break;
        case MD_BLOCK_QUOTE:
            flush_inline(ctx);
            pop_parent(ctx);
            break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            flush_inline(ctx);
            pop_parent(ctx);
            if (ctx->list_stack->len > 0) {
                g_array_set_size(ctx->list_stack, ctx->list_stack->len - 1);
            }
            break;
        case MD_BLOCK_LI:
            flush_inline(ctx);
            pop_parent(ctx);
            break;
        case MD_BLOCK_HR:
            break;
        case MD_BLOCK_TABLE:
            ctx->table_grid = NULL;
            break;
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
            break;
        case MD_BLOCK_TR:
            ctx->table_row++;
            ctx->table_col = 0;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            flush_table_cell(ctx);
            ctx->in_table_cell = FALSE;
            ctx->table_header_cell = FALSE;
            break;
        default:
            break;
    }
    return 0;
}

static int on_enter_span(MD_SPANTYPE type, void *detail, void *userdata) {
    MdCtx *ctx = (MdCtx *)userdata;
    GString *buf = ctx->inline_markup;

    switch (type) {
        case MD_SPAN_EM:
            g_string_append(buf, "<i>");
            break;
        case MD_SPAN_STRONG:
            g_string_append(buf, "<b>");
            break;
        case MD_SPAN_CODE:
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            g_string_append(buf,
                "<span background=\"#2d2d2d\" foreground=\"#e5c07b\">");
            break;
        case MD_SPAN_A: {
            const MD_SPAN_A_DETAIL *ad = (const MD_SPAN_A_DETAIL *)detail;
            char *href = ad ? attribute_to_string(&ad->href) : g_strdup("");
            char *escaped = g_markup_escape_text(href, -1);
            g_string_append_printf(buf, "<a href=\"%s\">", escaped);
            g_free(escaped);
            g_free(href);
            break;
        }
        case MD_SPAN_IMG: {
            const MD_SPAN_IMG_DETAIL *id = (const MD_SPAN_IMG_DETAIL *)detail;
            char *src = id ? attribute_to_string(&id->src) : g_strdup("");
            char *escaped = g_markup_escape_text(src, -1);
            g_string_append_printf(buf, "<a href=\"%s\">🖼 ", escaped);
            g_free(escaped);
            g_free(src);
            break;
        }
        case MD_SPAN_DEL:
            g_string_append(buf, "<span strikethrough=\"true\">");
            break;
        case MD_SPAN_U:
        case MD_SPAN_INS:
            g_string_append(buf, "<u>");
            break;
        case MD_SPAN_MARK:
            g_string_append(buf, "<span background=\"#f5c542\" foreground=\"#1e1e1e\">");
            break;
        case MD_SPAN_SUPERSCRIPT:
            g_string_append(buf, "<sup>");
            break;
        case MD_SPAN_SUBSCRIPT:
            g_string_append(buf, "<sub>");
            break;
        default:
            break;
    }
    return 0;
}

static int on_leave_span(MD_SPANTYPE type, void *detail, void *userdata) {
    (void)detail;
    MdCtx *ctx = (MdCtx *)userdata;
    GString *buf = ctx->inline_markup;

    switch (type) {
        case MD_SPAN_EM:
            g_string_append(buf, "</i>");
            break;
        case MD_SPAN_STRONG:
            g_string_append(buf, "</b>");
            break;
        case MD_SPAN_CODE:
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            g_string_append(buf, "</span>");
            break;
        case MD_SPAN_A:
        case MD_SPAN_IMG:
            g_string_append(buf, "</a>");
            break;
        case MD_SPAN_DEL:
            g_string_append(buf, "</span>");
            break;
        case MD_SPAN_U:
        case MD_SPAN_INS:
            g_string_append(buf, "</u>");
            break;
        case MD_SPAN_MARK:
            g_string_append(buf, "</span>");
            break;
        case MD_SPAN_SUPERSCRIPT:
            g_string_append(buf, "</sup>");
            break;
        case MD_SPAN_SUBSCRIPT:
            g_string_append(buf, "</sub>");
            break;
        default:
            break;
    }
    return 0;
}

static int on_text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata) {
    MdCtx *ctx = (MdCtx *)userdata;

    if (ctx->in_code_block) {
        g_string_append_len(ctx->code_buf, text, (gssize)size);
        return 0;
    }

    switch (type) {
        case MD_TEXT_NULLCHAR:
            g_string_append(ctx->inline_markup, "\xEF\xBF\xBD");
            break;
        case MD_TEXT_BR:
            g_string_append_c(ctx->inline_markup, '\n');
            break;
        case MD_TEXT_SOFTBR:
            g_string_append_c(ctx->inline_markup, ' ');
            break;
        case MD_TEXT_ENTITY:
            append_entity(ctx->inline_markup, text, size);
            break;
        default:
            append_escaped(ctx->inline_markup, text, size);
            break;
    }
    return 0;
}

GtkWidget *markdown_view_new(void) {
    GtkWidget *view = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(view, "md-view");
    return view;
}

void markdown_view_set_markdown(GtkWidget *view, const char *markdown) {
    if (!view || !GTK_IS_BOX(view)) return;

    GtkWidget *child = gtk_widget_get_first_child(view);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(view), child);
        child = next;
    }

    if (!markdown || !*markdown) return;

    MdCtx ctx = {0};
    ctx.root = view;
    ctx.parent_stack = g_ptr_array_new();
    ctx.inline_markup = g_string_new(NULL);
    ctx.code_buf = g_string_new(NULL);
    ctx.list_stack = g_array_new(FALSE, FALSE, sizeof(MdListState));
    g_ptr_array_add(ctx.parent_stack, view);

    MD_PARSER parser = {0};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML;
    parser.enter_block = on_enter_block;
    parser.leave_block = on_leave_block;
    parser.enter_span = on_enter_span;
    parser.leave_span = on_leave_span;
    parser.text = on_text;

    md_parse(markdown, (MD_SIZE)strlen(markdown), &parser, &ctx);

    g_free(ctx.code_lang);
    g_string_free(ctx.inline_markup, TRUE);
    g_string_free(ctx.code_buf, TRUE);
    g_array_free(ctx.list_stack, TRUE);
    g_ptr_array_free(ctx.parent_stack, TRUE);
}
