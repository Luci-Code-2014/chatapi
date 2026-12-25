#include "markdown.h"
#include "syntax_highlight.h"
#include "latex.h"
#include "emoji.h"
#include "i18n.h"
#include <md4c.h>
#include <string.h>

typedef struct {
    gboolean ordered;
    int next_number;
} MdListState;

#define KBD_MARK_OPEN '\x01'
#define KBD_MARK_CLOSE '\x02'
#define U_MARK_OPEN '\x03'
#define U_MARK_CLOSE '\x04'
#define SUB_MARK_OPEN '\x05'
#define SUB_MARK_CLOSE '\x06'
#define SUP_MARK_OPEN '\x07'
#define SUP_MARK_CLOSE '\x08'
#define KBD_OPEN_MARKUP "<span background=\"#4b5563\" foreground=\"#ffffff\" font_weight=\"bold\">"
#define KBD_CLOSE_MARKUP "</span>"

typedef struct {
    GtkWidget *root;
    GPtrArray *parent_stack;
    GString *inline_markup;
    GString *code_buf;
    gboolean in_code_block;
    char *code_lang;
    GString *math_buf;
    gboolean in_math;
    gboolean math_display;
    int heading_level;
    GArray *list_stack;
    gboolean in_table_cell;
    gboolean table_header_cell;
    GtkWidget *table_grid;
    int table_row;
    int table_col;
} MdCtx;

static GtkWidget *current_parent(MdCtx *ctx) {
    gsize n = ctx->parent_stack->len;
    if (n == 0) return ctx->root;
    return g_ptr_array_index(ctx->parent_stack, n - 1);
}

static void push_parent(MdCtx *ctx, GtkWidget *widget) {
    g_ptr_array_add(ctx->parent_stack, widget);
}

static void pop_parent(MdCtx *ctx) {
    guint len = ctx->parent_stack->len;
    if (len > 0) {
        g_ptr_array_set_size(ctx->parent_stack, (gint)(len - 1u));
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

static void append_escaped_with_kbd(GString *out, const char *text, gsize len) {
    gsize start = 0;
    for (gsize i = 0; i < len; i++) {
        char c = text[i];
        if (c < 1 || c > 8) continue;
        if (i > start) append_escaped(out, text + start, i - start);
        switch (c) {
            case KBD_MARK_OPEN: g_string_append(out, KBD_OPEN_MARKUP); break;
            case KBD_MARK_CLOSE: g_string_append(out, KBD_CLOSE_MARKUP); break;
            case U_MARK_OPEN: g_string_append(out, "<u>"); break;
            case U_MARK_CLOSE: g_string_append(out, "</u>"); break;
            case SUB_MARK_OPEN: g_string_append(out, "<sub>"); break;
            case SUB_MARK_CLOSE: g_string_append(out, "</sub>"); break;
            case SUP_MARK_OPEN: g_string_append(out, "<sup>"); break;
            case SUP_MARK_CLOSE: g_string_append(out, "</sup>"); break;
            default: break;
        }
        start = i + 1;
    }
    if (start < len) append_escaped(out, text + start, len - start);
}

static gboolean match_html_tag(const char *line, gsize len, gsize i,
                               const char *name, gboolean closing, gsize *out_end) {
    if (i >= len || line[i] != '<') return FALSE;
    gsize p = i + 1;
    if (closing) {
        if (p >= len || line[p] != '/') return FALSE;
        p++;
    }
    gsize name_len = strlen(name);
    if (p + name_len > len) return FALSE;
    if (g_ascii_strncasecmp(line + p, name, name_len) != 0) return FALSE;
    p += name_len;
    if (p < len && g_ascii_isalnum(line[p])) return FALSE;
    if (closing) {
        while (p < len && (line[p] == ' ' || line[p] == '\t')) p++;
        if (p >= len || line[p] != '>') return FALSE;
        *out_end = p + 1;
        return TRUE;
    }
    if (p < len && line[p] == '>') {
        *out_end = p + 1;
        return TRUE;
    }
    if (p >= len || (line[p] != ' ' && line[p] != '\t')) return FALSE;
    while (p < len && line[p] != '>') p++;
    if (p >= len) return FALSE;
    *out_end = p + 1;
    return TRUE;
}

static void append_kbd_line(GString *out, const char *line, gsize len) {
    gsize i = 0;
    int inline_ticks = 0;
    while (i < len) {
        if (line[i] == '`') {
            gsize run = 1;
            while (i + run < len && line[i + run] == '`') run++;
            if (inline_ticks == 0) inline_ticks = (int)run;
            else if ((gsize)inline_ticks == run) inline_ticks = 0;
            g_string_append_len(out, line + i, (gssize)run);
            i += run;
            continue;
        }
        if (inline_ticks == 0 && line[i] == ':') {
            gsize j = i + 1;
            while (j < len && (j - i) <= 32 &&
                   (g_ascii_isalnum(line[j]) || line[j] == '_' || line[j] == '+' || line[j] == '-')) {
                j++;
            }
            if (j > i + 1 && j < len && line[j] == ':') {
                const char *emoji = emoji_from_shortcode(line + i + 1, j - i - 1);
                if (emoji) {
                    g_string_append(out, emoji);
                    i = j + 1;
                    continue;
                }
            }
        }
        if (inline_ticks == 0 && line[i] == '<') {
            struct { const char *name; gboolean closing; char mark; } specs[] = {
                {"kbd", FALSE, KBD_MARK_OPEN}, {"kbd", TRUE, KBD_MARK_CLOSE},
                {"u", FALSE, U_MARK_OPEN}, {"u", TRUE, U_MARK_CLOSE},
                {"ins", FALSE, U_MARK_OPEN}, {"ins", TRUE, U_MARK_CLOSE},
                {"sub", FALSE, SUB_MARK_OPEN}, {"sub", TRUE, SUB_MARK_CLOSE},
                {"sup", FALSE, SUP_MARK_OPEN}, {"sup", TRUE, SUP_MARK_CLOSE},
            };
            gboolean matched = FALSE;
            for (guint s = 0; s < G_N_ELEMENTS(specs); s++) {
                gsize end = 0;
                if (match_html_tag(line, len, i, specs[s].name, specs[s].closing, &end)) {
                    g_string_append_c(out, specs[s].mark);
                    i = end;
                    matched = TRUE;
                    break;
                }
            }
            if (matched) continue;
        }
        g_string_append_c(out, line[i]);
        i++;
    }
}

static char *preprocess_kbd(const char *markdown) {
    GString *out = g_string_new(NULL);
    gboolean in_fence = FALSE;
    char fence_char = 0;
    gsize fence_len = 0;
    const char *p = markdown;
    while (*p) {
        const char *nl = strchr(p, '\n');
        gsize len = nl ? (gsize)(nl - p + 1) : strlen(p);
        gsize content_len = (len > 0 && p[len - 1] == '\n') ? len - 1 : len;

        gsize pos = 0;
        int spaces = 0;
        while (pos < content_len && p[pos] == ' ' && spaces < 4) {
            pos++;
            spaces++;
        }
        gboolean is_fence_line = FALSE;
        if (pos < content_len && (p[pos] == '`' || p[pos] == '~')) {
            char c = p[pos];
            gsize run = 0;
            while (pos + run < content_len && p[pos + run] == c) run++;
            if (run >= 3) {
                is_fence_line = TRUE;
                if (!in_fence) {
                    in_fence = TRUE;
                    fence_char = c;
                    fence_len = run;
                } else if (c == fence_char && run >= fence_len) {
                    in_fence = FALSE;
                }
            }
        }

        if (in_fence || is_fence_line) {
            g_string_append_len(out, p, (gssize)len);
        } else {
            append_kbd_line(out, p, content_len);
            if (len > content_len) g_string_append_c(out, '\n');
        }
        p += len;
    }
    return g_string_free(out, FALSE);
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

static GtkWidget *create_mermaid_block(const char *code) {
    static GRegex *edge_re = NULL;
    if (!edge_re) {
        edge_re = g_regex_new(
            "^\\s*([A-Za-z0-9_]+)(?:\\[([^\\]]*)\\]|\\(([^)]*)\\))?\\s*(?:-->|---|==>|-\\.->|\\.\\.->)\\s*([A-Za-z0-9_]+)(?:\\[([^\\]]*)\\]|\\(([^)]*)\\))?",
            G_REGEX_OPTIMIZE, 0, NULL);
    }
    if (!code || !*code || !edge_re) return NULL;

    char **lines = g_strsplit(code, "\n", -1);
    GArray *rows = g_array_new(FALSE, FALSE, sizeof(char *));
    for (int i = 0; lines[i]; i++) {
        GMatchInfo *m = NULL;
        g_regex_match(edge_re, lines[i], 0, &m);
        if (m && g_match_info_matches(m)) {
            char *id_a = g_match_info_fetch(m, 1);
            char *label_a = g_match_info_fetch(m, 2);
            if (!label_a || !*label_a) { g_free(label_a); label_a = g_match_info_fetch(m, 3); }
            char *id_b = g_match_info_fetch(m, 4);
            char *label_b = g_match_info_fetch(m, 5);
            if (!label_b || !*label_b) { g_free(label_b); label_b = g_match_info_fetch(m, 6); }
            const char *disp_a = (label_a && *label_a) ? label_a : id_a;
            const char *disp_b = (label_b && *label_b) ? label_b : id_b;
            char *row_text = g_strdup_printf("%s  →  %s", disp_a, disp_b);
            g_array_append_val(rows, row_text);
            g_free(id_a); g_free(label_a); g_free(id_b); g_free(label_b);
        }
        if (m) g_match_info_free(m);
    }
    g_strfreev(lines);
    if (rows->len == 0) {
        g_array_free(rows, TRUE);
        return NULL;
    }

    GtkWidget *frame = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(frame, "md-code-block");
    gtk_widget_add_css_class(frame, "md-mermaid");
    GtkWidget *title = gtk_label_new("mermaid");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "md-code-lang");
    gtk_box_append(GTK_BOX(frame), title);

    GtkWidget *diagram = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(diagram, "md-mermaid-diagram");
    for (guint i = 0; i < rows->len; i++) {
        char **row_text = &g_array_index(rows, char *, i);
        GtkWidget *label = gtk_label_new(*row_text);
        gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
        gtk_label_set_selectable(GTK_LABEL(label), TRUE);
        gtk_widget_add_css_class(label, "md-mermaid-row");
        gtk_box_append(GTK_BOX(diagram), label);
    }
    gtk_box_append(GTK_BOX(frame), diagram);
    for (guint i = 0; i < rows->len; i++) g_free(g_array_index(rows, char *, i));
    g_array_free(rows, TRUE);
    return frame;
}

static GtkWidget *create_code_block(const char *code, const char *lang) {
    char *lang_lower = g_ascii_strdown(lang ? lang : "", -1);
    if (g_strcmp0(lang_lower, "mermaid") == 0) {
        GtkWidget *mermaid = create_mermaid_block(code);
        if (mermaid) {
            g_free(lang_lower);
            return mermaid;
        }
    }
    g_free(lang_lower);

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

    if (i18n_get_code_line_numbers()) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(row, "md-code-row");
        GString *nums = g_string_new(NULL);
        int line_count = 1;
        for (const char *p = code ? code : ""; *p; p++) {
            if (*p == '\n') line_count++;
        }
        for (int i = 1; i <= line_count; i++) {
            g_string_append_printf(nums, "%d%s", i, i < line_count ? "\n" : "");
        }
        char *escaped = g_markup_escape_text(nums->str, -1);
        char *num_markup = g_strdup_printf("<span foreground=\"#7d8590\">%s</span>", escaped);
        g_free(escaped);
        g_string_free(nums, TRUE);

        GtkWidget *num_label = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(num_label), num_markup);
        g_free(num_markup);
        gtk_label_set_xalign(GTK_LABEL(num_label), 1.0f);
        gtk_label_set_justify(GTK_LABEL(num_label), GTK_JUSTIFY_RIGHT);
        gtk_label_set_width_chars(GTK_LABEL(num_label), 3);
        gtk_widget_set_valign(num_label, GTK_ALIGN_START);
        gtk_widget_add_css_class(num_label, "md-code-lines");
        gtk_box_append(GTK_BOX(row), num_label);
        gtk_box_append(GTK_BOX(row), label);
        gtk_box_append(GTK_BOX(frame), row);
    } else {
        gtk_box_append(GTK_BOX(frame), label);
    }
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
        case MD_BLOCK_HTML:
        case MD_BLOCK_BLANK:
            break;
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
            gtk_grid_set_column_spacing(GTK_GRID(grid), 0);
            gtk_grid_set_row_spacing(GTK_GRID(grid), 0);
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
        case MD_BLOCK_FOOTNOTE_DEF_SECTION: {
            flush_inline(ctx);
            GtkWidget *footnotes = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            gtk_widget_add_css_class(footnotes, "md-footnotes");
            gtk_box_append(GTK_BOX(current_parent(ctx)), footnotes);
            push_parent(ctx, footnotes);
            break;
        }
        case MD_BLOCK_ADMONITION: {
            flush_inline(ctx);
            const MD_BLOCK_ADMONITION_DETAIL *ad = (const MD_BLOCK_ADMONITION_DETAIL *)detail;
            char *type_raw = ad ? attribute_to_string(&ad->type) : g_strdup("note");
            g_strstrip(type_raw);
            char *ad_type = g_ascii_strdown(type_raw, -1);
            const char *icon = "ℹ";
            const char *color = "#64d2ff";
            if (g_strcmp0(ad_type, "tip") == 0) { icon = "💡"; color = "#30d158"; }
            else if (g_strcmp0(ad_type, "important") == 0) { icon = "❗"; color = "#bf5af2"; }
            else if (g_strcmp0(ad_type, "warning") == 0) { icon = "⚠"; color = "#ff9f0a"; }
            else if (g_strcmp0(ad_type, "caution") == 0) { icon = "⛔"; color = "#ff453a"; }
            char *upper = g_ascii_strup(ad_type, -1);
            char *escaped_type = g_markup_escape_text(upper, -1);
            char *title_markup = g_strdup_printf(
                "<span foreground=\"%s\" font_weight=\"bold\">%s %s</span>",
                color, icon, escaped_type);
            g_free(upper);
            g_free(escaped_type);

            GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            gtk_widget_add_css_class(box, "md-admonition");
            char *type_class = g_strdup_printf("md-admonition-%s", ad_type);
            gtk_widget_add_css_class(box, type_class);
            g_free(type_class);
            GtkWidget *title = gtk_label_new(NULL);
            gtk_label_set_markup(GTK_LABEL(title), title_markup);
            g_free(title_markup);
            gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
            gtk_widget_add_css_class(title, "md-admonition-title");
            gtk_box_append(GTK_BOX(box), title);
            gtk_box_append(GTK_BOX(current_parent(ctx)), box);
            push_parent(ctx, box);
            g_free(type_raw);
            g_free(ad_type);
            break;
        }
        case MD_BLOCK_FOOTNOTE_DEF: {
            flush_inline(ctx);
            const MD_BLOCK_FOOTNOTE_DEF_DETAIL *fd = (const MD_BLOCK_FOOTNOTE_DEF_DETAIL *)detail;
            char *label = fd ? attribute_to_string(&fd->label) : g_strdup("");
            g_strstrip(label);
            char *marker_text = NULL;
            if (label && *label) {
                marker_text = g_strdup_printf("[%s]", label);
            } else {
                marker_text = g_strdup_printf("[%u]", fd ? fd->id : 0u);
            }
            g_free(label);

            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            gtk_widget_add_css_class(row, "md-footnote-item");
            GtkWidget *marker = gtk_label_new(marker_text);
            g_free(marker_text);
            gtk_label_set_xalign(GTK_LABEL(marker), 0.0f);
            gtk_widget_set_valign(marker, GTK_ALIGN_START);
            gtk_widget_add_css_class(marker, "md-footnote-marker");
            GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            gtk_widget_set_hexpand(content, TRUE);
            gtk_widget_add_css_class(content, "md-footnote-content");
            gtk_box_append(GTK_BOX(row), marker);
            gtk_box_append(GTK_BOX(row), content);
            gtk_box_append(GTK_BOX(current_parent(ctx)), row);
            push_parent(ctx, content);
            break;
        }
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
        case MD_BLOCK_DOC:
        case MD_BLOCK_HTML:
        case MD_BLOCK_BLANK:
            break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            flush_inline(ctx);
            pop_parent(ctx);
            break;
        case MD_BLOCK_FOOTNOTE_DEF:
            flush_inline(ctx);
            pop_parent(ctx);
            break;
        case MD_BLOCK_ADMONITION:
            flush_inline(ctx);
            pop_parent(ctx);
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
        case MD_SPAN_WIKILINK:
        case MD_SPAN_SPOILER:
            break;
        case MD_SPAN_EM:
            g_string_append(buf, "<i>");
            break;
        case MD_SPAN_STRONG:
            g_string_append(buf, "<b>");
            break;
        case MD_SPAN_CODE:
            g_string_append(buf,
                "<span background=\"#2d2d2d\" foreground=\"#e5c07b\">");
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            ctx->in_math = TRUE;
            ctx->math_display = (type == MD_SPAN_LATEXMATH_DISPLAY);
            g_string_truncate(ctx->math_buf, 0);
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
            g_string_append(buf, "<span background=\"#ffd60a\" foreground=\"#1c1c1e\" font_weight=\"bold\">");
            break;
        case MD_SPAN_SUPERSCRIPT:
            g_string_append(buf, "<sup>");
            break;
        case MD_SPAN_SUBSCRIPT:
            g_string_append(buf, "<sub>");
            break;
        case MD_SPAN_FOOTNOTE_REF: {
            const MD_SPAN_FOOTNOTE_REF_DETAIL *fd = (const MD_SPAN_FOOTNOTE_REF_DETAIL *)detail;
            char *label = fd ? attribute_to_string(&fd->label) : g_strdup("");
            g_strstrip(label);
            char *escaped = g_markup_escape_text((label && *label) ? label : "", -1);
            if (label && *label) {
                g_string_append_printf(buf,
                    "<sup><span foreground=\"#8ab4f8\">[%s]</span></sup>", escaped);
            } else {
                g_string_append_printf(buf,
                    "<sup><span foreground=\"#8ab4f8\">[%u]</span></sup>", fd ? fd->id : 0u);
            }
            g_free(escaped);
            g_free(label);
            break;
        }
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
        case MD_SPAN_WIKILINK:
        case MD_SPAN_SPOILER:
        case MD_SPAN_FOOTNOTE_REF:
            break;
        case MD_SPAN_EM:
            g_string_append(buf, "</i>");
            break;
        case MD_SPAN_STRONG:
            g_string_append(buf, "</b>");
            break;
        case MD_SPAN_CODE:
            g_string_append(buf, "</span>");
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY: {
            char *math_markup = latex_to_pango_markup(ctx->math_buf->str, ctx->math_display);
            g_string_append(buf, math_markup);
            g_free(math_markup);
            ctx->in_math = FALSE;
            ctx->math_display = FALSE;
            g_string_truncate(ctx->math_buf, 0);
            break;
        }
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

    if (ctx->in_math || type == MD_TEXT_LATEXMATH) {
        g_string_append_len(ctx->math_buf, text, (gssize)size);
        return 0;
    }

    if (ctx->in_code_block) {
        g_string_append_len(ctx->code_buf, text, (gssize)size);
        return 0;
    }

    switch (type) {
        case MD_TEXT_NORMAL:
        case MD_TEXT_CODE:
        case MD_TEXT_HTML:
        case MD_TEXT_LATEXMATH:
            append_escaped_with_kbd(ctx->inline_markup, text, size);
            break;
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
            append_escaped_with_kbd(ctx->inline_markup, text, size);
            break;
    }
    return 0;
}

static char *preprocess_alert_markers(const char *markdown) {
    GString *out = g_string_new(NULL);
    gboolean in_fence = FALSE;
    char fence_char = 0;
    gsize fence_len = 0;
    const char *p = markdown;
    while (*p) {
        const char *nl = strchr(p, '\n');
        gsize len = nl ? (gsize)(nl - p + 1) : strlen(p);
        gsize content_len = (len > 0 && p[len - 1] == '\n') ? len - 1 : len;
        gsize pos = 0;
        int spaces = 0;
        while (pos < content_len && p[pos] == ' ' && spaces < 4) { pos++; spaces++; }
        gboolean is_fence_line = FALSE;
        if (pos < content_len && (p[pos] == '`' || p[pos] == '~')) {
            char c = p[pos];
            gsize run = 0;
            while (pos + run < content_len && p[pos + run] == c) run++;
            if (run >= 3) {
                is_fence_line = TRUE;
                if (!in_fence) { in_fence = TRUE; fence_char = c; fence_len = run; }
                else if (c == fence_char && run >= fence_len) in_fence = FALSE;
            }
        }
        if (!in_fence && !is_fence_line) {
            gsize a = pos;
            gboolean bracket_bang = FALSE;
            if (a < content_len && p[a] == '!') {
                a++;
                if (a < content_len && p[a] == '[') { a++; bracket_bang = TRUE; }
            } else if (a < content_len && p[a] == '[') {
                a++;
                if (a < content_len && p[a] == '!') { a++; bracket_bang = TRUE; }
            }
            if (bracket_bang) {
                gsize tstart = a;
                while (a < content_len && p[a] != ']') a++;
                if (a < content_len && p[a] == ']') {
                    gsize tend = a;
                    gsize after = a + 1;
                    while (after < content_len && (p[after] == ' ' || p[after] == '\t')) after++;
                    gboolean is_alert = (after == content_len);
                    if (is_alert) {
                        char *name = g_ascii_strdown(p + tstart, (gssize)(tend - tstart));
                        if (g_strcmp0(name, "note") && g_strcmp0(name, "tip") &&
                            g_strcmp0(name, "important") && g_strcmp0(name, "warning") &&
                            g_strcmp0(name, "caution")) is_alert = FALSE;
                        if (is_alert) {
                            char *upper = g_ascii_strup(name, -1);
                            g_string_append_printf(out, "> [!%s]\n", upper);
                            g_free(upper);
                            if (len > content_len) {
                                p += len;
                                while (*p) {
                                    const char *nl2 = strchr(p, '\n');
                                    gsize len2 = nl2 ? (gsize)(nl2 - p + 1) : strlen(p);
                                    gsize clen2 = (len2 > 0 && p[len2 - 1] == '\n') ? len2 - 1 : len2;
                                    gsize k = 0;
                                    while (k < clen2 && (p[k] == ' ' || p[k] == '\t')) k++;
                                    if (k == clen2) break;
                                    g_string_append(out, "> ");
                                    g_string_append_len(out, p, (gssize)len2);
                                    p += len2;
                                }
                                g_free(name);
                                continue;
                            }
                            g_free(name);
                            p += len;
                            continue;
                        }
                        g_free(name);
                    }
                }
            }
        }
        g_string_append_len(out, p, (gssize)len);
        p += len;
    }
    return g_string_free(out, FALSE);
}

static void render_markdown_fragment(GtkWidget *parent, const char *markdown) {
    if (!parent || !markdown || !*markdown) return;

    MdCtx ctx = {0};
    ctx.root = parent;
    ctx.parent_stack = g_ptr_array_new();
    ctx.inline_markup = g_string_new(NULL);
    ctx.code_buf = g_string_new(NULL);
    ctx.math_buf = g_string_new(NULL);
    ctx.list_stack = g_array_new(FALSE, FALSE, sizeof(MdListState));
    g_ptr_array_add(ctx.parent_stack, parent);

    MD_PARSER parser = {0};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML | MD_FLAG_FOOTNOTES |
                   MD_FLAG_LATEXMATHSPANS | MD_FLAG_UNDERLINE | MD_FLAG_INSERT |
                   MD_FLAG_SUPERSCRIPTS | MD_FLAG_SUBSCRIPTS |
                   MD_FLAG_ADMONITIONS | MD_FLAG_HIGHLIGHT;
    parser.enter_block = on_enter_block;
    parser.leave_block = on_leave_block;
    parser.enter_span = on_enter_span;
    parser.leave_span = on_leave_span;
    parser.text = on_text;

    char *prepared = preprocess_kbd(markdown);
    char *alerted = preprocess_alert_markers(prepared);
    md_parse(alerted, (MD_SIZE)strlen(alerted), &parser, &ctx);
    g_free(alerted);
    g_free(prepared);

    g_free(ctx.code_lang);
    g_string_free(ctx.inline_markup, TRUE);
    g_string_free(ctx.code_buf, TRUE);
    g_string_free(ctx.math_buf, TRUE);
    g_array_free(ctx.list_stack, TRUE);
    g_ptr_array_free(ctx.parent_stack, TRUE);
}

static GRegex *get_details_open_regex(void) {
    static GRegex *re = NULL;
    if (!re) {
        re = g_regex_new("(?i)<details\\b[^>]*>", G_REGEX_OPTIMIZE, 0, NULL);
    }
    return re;
}

static GRegex *get_details_tag_regex(void) {
    static GRegex *re = NULL;
    if (!re) {
        re = g_regex_new("(?i)<details\\b[^>]*>|</details\\s*>", G_REGEX_OPTIMIZE, 0, NULL);
    }
    return re;
}

static GRegex *get_summary_regex(void) {
    static GRegex *re = NULL;
    if (!re) {
        re = g_regex_new("^\\s*<summary\\b[^>]*>([\\s\\S]*?)</summary\\s*>",
                         G_REGEX_CASELESS | G_REGEX_DOTALL | G_REGEX_OPTIMIZE, 0, NULL);
    }
    return re;
}

static gboolean position_in_code_fence(const char *markdown, gint pos) {
    gboolean in_fence = FALSE;
    char fence_char = 0;
    gsize fence_len = 0;
    gint i = 0;
    while (markdown[i] && i < pos) {
        gint line_start = i;
        while (markdown[i] && markdown[i] != '\n') i++;
        gint line_end = i;
        if (markdown[i] == '\n') i++;

        gint p = line_start;
        int spaces = 0;
        while (p < line_end && markdown[p] == ' ' && spaces < 4) {
            p++;
            spaces++;
        }
        if (p < line_end && (markdown[p] == '`' || markdown[p] == '~')) {
            char c = markdown[p];
            gsize run = 0;
            while (p + (gint)run < line_end && markdown[p + (gint)run] == c) run++;
            if (run >= 3) {
                if (!in_fence) {
                    in_fence = TRUE;
                    fence_char = c;
                    fence_len = run;
                } else if (c == fence_char && run >= fence_len) {
                    in_fence = FALSE;
                }
            }
        }
    }
    return in_fence;
}

static void render_markdown_with_details(GtkWidget *parent, const char *markdown);

static void render_details_block(GtkWidget *parent, const char *open_tag,
                                 const char *inner) {
    const char *summary_text = NULL;
    char *summary_alloc = NULL;
    char *body = NULL;

    const char *inner_start = inner;
    GMatchInfo *summary_match = NULL;
    g_regex_match(get_summary_regex(), inner, 0, &summary_match);
    if (summary_match && g_match_info_matches(summary_match)) {
        gint ss = -1, se = -1, ms = -1, me = -1;
        if (g_match_info_fetch_pos(summary_match, 1, &ss, &se) && ss >= 0 && se >= 0) {
            summary_alloc = g_strndup(inner + ss, (gsize)(se - ss));
            g_strstrip(summary_alloc);
            summary_text = summary_alloc;
        }
        if (g_match_info_fetch_pos(summary_match, 0, &ms, &me) && ms >= 0) {
            inner_start = inner + me;
        }
    }
    if (summary_match) g_match_info_free(summary_match);

    body = g_strdup(inner_start);
    g_strstrip(body);

    GtkWidget *expander = gtk_expander_new(NULL);
    gtk_widget_add_css_class(expander, "md-details");
    GtkWidget *summary_label = gtk_label_new((summary_text && *summary_text)
        ? summary_text
        : i18n_get("details"));
    gtk_label_set_xalign(GTK_LABEL(summary_label), 0.0f);
    gtk_widget_add_css_class(summary_label, "md-summary");
    gtk_expander_set_label_widget(GTK_EXPANDER(expander), summary_label);

    char *tag_lower = g_ascii_strdown(open_tag ? open_tag : "", -1);
    gboolean is_open = strstr(tag_lower, " open") || strstr(tag_lower, "\topen") ||
                       strstr(tag_lower, "\nopen") || strstr(tag_lower, "<details open");
    g_free(tag_lower);
    gtk_expander_set_expanded(GTK_EXPANDER(expander), is_open);

    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(content, "md-details-body");
    if (*body) render_markdown_with_details(content, body);
    gtk_expander_set_child(GTK_EXPANDER(expander), content);

    gtk_box_append(GTK_BOX(parent), expander);
    g_free(summary_alloc);
    g_free(body);
}

static void render_markdown_with_details(GtkWidget *parent, const char *markdown) {
    if (!parent || !markdown || !*markdown) return;

    const char *cursor = markdown;
    while (cursor && *cursor) {
        const char *search = cursor;
        gboolean found = FALSE;
        GMatchInfo *open_match = NULL;
        gint before_len = 0;
        gint open_abs_start = 0, open_abs_end = 0;

        while (*search) {
            g_regex_match(get_details_open_regex(), search, 0, &open_match);
            if (!open_match || !g_match_info_matches(open_match)) {
                if (open_match) g_match_info_free(open_match);
                open_match = NULL;
                break;
            }
            gint os = -1, oe = -1;
            g_match_info_fetch_pos(open_match, 0, &os, &oe);
            gint abs_start = (gint)(search - markdown) + os;
            if (position_in_code_fence(markdown, abs_start)) {
                g_match_info_free(open_match);
                open_match = NULL;
                search += oe;
                continue;
            }
            found = TRUE;
            before_len = abs_start - (gint)(cursor - markdown);
            open_abs_start = abs_start;
            open_abs_end = (gint)(search - markdown) + oe;
            break;
        }

        if (!found) {
            if (open_match) g_match_info_free(open_match);
            render_markdown_fragment(parent, cursor);
            break;
        }
        if (before_len > 0) {
            char *before = g_strndup(cursor, (gsize)before_len);
            render_markdown_fragment(parent, before);
            g_free(before);
        }
        if (open_match) {
            g_match_info_free(open_match);
            open_match = NULL;
        }

        int depth = 1;
        gint close_abs_start = -1, close_abs_end = -1;
        const char *tag_search = markdown + open_abs_end;
        while (*tag_search) {
            GMatchInfo *tag_match = NULL;
            g_regex_match(get_details_tag_regex(), tag_search, 0, &tag_match);
            if (!tag_match || !g_match_info_matches(tag_match)) {
                if (tag_match) g_match_info_free(tag_match);
                break;
            }
            gint ts = -1, te = -1;
            g_match_info_fetch_pos(tag_match, 0, &ts, &te);
            gint abs_start = (gint)(tag_search - markdown) + ts;
            gint abs_end = (gint)(tag_search - markdown) + te;
            if (position_in_code_fence(markdown, abs_start)) {
                g_match_info_free(tag_match);
                tag_search += te;
                continue;
            }
            gboolean is_close = (markdown[abs_start] == '<' &&
                                 abs_start + 1 < abs_end &&
                                 markdown[abs_start + 1] == '/');
            if (is_close) depth--;
            else depth++;
            g_match_info_free(tag_match);
            if (depth == 0) {
                close_abs_start = abs_start;
                close_abs_end = abs_end;
                break;
            }
            tag_search += te;
        }

        if (close_abs_start < 0) {
            render_markdown_fragment(parent, markdown + open_abs_start);
            break;
        }

        char *open_tag = g_strndup(markdown + open_abs_start,
                                   (gsize)(open_abs_end - open_abs_start));
        char *inner = g_strndup(markdown + open_abs_end,
                                (gsize)(close_abs_start - open_abs_end));
        render_details_block(parent, open_tag, inner);
        g_free(open_tag);
        g_free(inner);

        cursor = markdown + close_abs_end;
    }
}

typedef struct {
    GString *out;
    GString *math_buf;
    gboolean in_math;
    int table_col;
} PlainCtx;

static void plain_append_bytes(PlainCtx *ctx, const char *text, gsize size) {
    for (gsize i = 0; i < size; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c >= 1 && c <= 8) continue;
        g_string_append_c(ctx->out, (char)c);
    }
}

static void plain_ensure_newline(PlainCtx *ctx) {
    if (ctx->out->len > 0 && ctx->out->str[ctx->out->len - 1] != '\n') {
        g_string_append_c(ctx->out, '\n');
    }
}

static char *strip_pango_markup(const char *markup) {
    GString *out = g_string_new(NULL);
    gboolean in_tag = FALSE;
    for (const char *p = markup ? markup : ""; *p; p++) {
        if (*p == '<') { in_tag = TRUE; continue; }
        if (*p == '>') { in_tag = FALSE; continue; }
        if (!in_tag) g_string_append_c(out, *p);
    }
    char *tmp = g_string_free(out, FALSE);
    GString *plain = g_string_new(NULL);
    for (const char *p = tmp; *p;) {
        if (strncmp(p, "&amp;", 5) == 0) { g_string_append_c(plain, '&'); p += 5; }
        else if (strncmp(p, "&lt;", 4) == 0) { g_string_append_c(plain, '<'); p += 4; }
        else if (strncmp(p, "&gt;", 4) == 0) { g_string_append_c(plain, '>'); p += 4; }
        else if (strncmp(p, "&quot;", 6) == 0) { g_string_append_c(plain, '"'); p += 6; }
        else if (strncmp(p, "&apos;", 6) == 0) { g_string_append_c(plain, '\''); p += 6; }
        else { g_string_append_c(plain, *p); p++; }
    }
    g_free(tmp);
    return g_string_free(plain, FALSE);
}

static int plain_enter_block(MD_BLOCKTYPE type, void *detail, void *userdata) {
    (void)detail;
    PlainCtx *ctx = (PlainCtx *)userdata;
    switch (type) {
        case MD_BLOCK_H:
        case MD_BLOCK_P:
        case MD_BLOCK_CODE:
        case MD_BLOCK_QUOTE:
        case MD_BLOCK_ADMONITION:
            if (ctx->out->len > 0) plain_ensure_newline(ctx);
            break;
        case MD_BLOCK_LI:
            if (ctx->out->len > 0) plain_ensure_newline(ctx);
            g_string_append(ctx->out, "• ");
            break;
        case MD_BLOCK_TR:
            if (ctx->out->len > 0) plain_ensure_newline(ctx);
            ctx->table_col = 0;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (ctx->table_col++ > 0) g_string_append(ctx->out, " | ");
            break;
        case MD_BLOCK_HR:
            if (ctx->out->len > 0) plain_ensure_newline(ctx);
            g_string_append(ctx->out, "---\n");
            break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            if (ctx->out->len > 0) plain_ensure_newline(ctx);
            break;
        case MD_BLOCK_DOC:
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
        case MD_BLOCK_HTML:
        case MD_BLOCK_TABLE:
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
        case MD_BLOCK_FOOTNOTE_DEF:
        case MD_BLOCK_BLANK:
            break;
        default:
            break;
    }
    return 0;
}

static int plain_leave_block(MD_BLOCKTYPE type, void *detail, void *userdata) {
    (void)detail;
    PlainCtx *ctx = (PlainCtx *)userdata;
    switch (type) {
        case MD_BLOCK_H:
        case MD_BLOCK_P:
        case MD_BLOCK_LI:
        case MD_BLOCK_CODE:
        case MD_BLOCK_TR:
        case MD_BLOCK_QUOTE:
        case MD_BLOCK_FOOTNOTE_DEF:
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
        case MD_BLOCK_ADMONITION:
            plain_ensure_newline(ctx);
            break;
        case MD_BLOCK_DOC:
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
        case MD_BLOCK_HR:
        case MD_BLOCK_HTML:
        case MD_BLOCK_TABLE:
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
        case MD_BLOCK_BLANK:
            break;
        default:
            break;
    }
    return 0;
}

static int plain_enter_span(MD_SPANTYPE type, void *detail, void *userdata) {
    (void)detail;
    PlainCtx *ctx = (PlainCtx *)userdata;
    if (type == MD_SPAN_LATEXMATH || type == MD_SPAN_LATEXMATH_DISPLAY) {
        ctx->in_math = TRUE;
        g_string_truncate(ctx->math_buf, 0);
    } else if (type == MD_SPAN_IMG) {
        g_string_append(ctx->out, "🖼 ");
    }
    return 0;
}

static int plain_leave_span(MD_SPANTYPE type, void *detail, void *userdata) {
    (void)detail;
    PlainCtx *ctx = (PlainCtx *)userdata;
    if (type == MD_SPAN_LATEXMATH || type == MD_SPAN_LATEXMATH_DISPLAY) {
        char *markup = latex_to_pango_markup(ctx->math_buf->str,
                                             type == MD_SPAN_LATEXMATH_DISPLAY);
        char *text = strip_pango_markup(markup);
        g_string_append(ctx->out, text);
        g_free(text);
        g_free(markup);
        ctx->in_math = FALSE;
        g_string_truncate(ctx->math_buf, 0);
    }
    return 0;
}

static int plain_text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata) {
    PlainCtx *ctx = (PlainCtx *)userdata;
    if (ctx->in_math || type == MD_TEXT_LATEXMATH) {
        g_string_append_len(ctx->math_buf, text, (gssize)size);
        return 0;
    }
    switch (type) {
        case MD_TEXT_NORMAL:
        case MD_TEXT_CODE:
        case MD_TEXT_HTML:
        case MD_TEXT_LATEXMATH:
            plain_append_bytes(ctx, text, size);
            break;
        case MD_TEXT_NULLCHAR:
            break;
        case MD_TEXT_BR:
            g_string_append_c(ctx->out, '\n');
            break;
        case MD_TEXT_SOFTBR:
            g_string_append_c(ctx->out, ' ');
            break;
        case MD_TEXT_ENTITY:
            if (size == 5 && strncmp(text, "&amp;", 5) == 0) g_string_append_c(ctx->out, '&');
            else if (size == 4 && strncmp(text, "&lt;", 4) == 0) g_string_append_c(ctx->out, '<');
            else if (size == 4 && strncmp(text, "&gt;", 4) == 0) g_string_append_c(ctx->out, '>');
            else if (size == 6 && strncmp(text, "&quot;", 6) == 0) g_string_append_c(ctx->out, '"');
            else if (size == 5 && strncmp(text, "&nbsp;", 5) == 0) g_string_append_c(ctx->out, ' ');
            else plain_append_bytes(ctx, text, size);
            break;
        default:
            plain_append_bytes(ctx, text, size);
            break;
    }
    return 0;
}

char *markdown_to_plain_text(const char *markdown) {
    if (!markdown || !*markdown) return g_strdup("");
    char *prepared = preprocess_kbd(markdown);
    char *alerted = preprocess_alert_markers(prepared);

    PlainCtx ctx = {0};
    ctx.out = g_string_new(NULL);
    ctx.math_buf = g_string_new(NULL);

    MD_PARSER parser = {0};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML | MD_FLAG_FOOTNOTES |
                   MD_FLAG_LATEXMATHSPANS | MD_FLAG_UNDERLINE | MD_FLAG_INSERT |
                   MD_FLAG_SUPERSCRIPTS | MD_FLAG_SUBSCRIPTS |
                   MD_FLAG_ADMONITIONS | MD_FLAG_HIGHLIGHT;
    parser.enter_block = plain_enter_block;
    parser.leave_block = plain_leave_block;
    parser.enter_span = plain_enter_span;
    parser.leave_span = plain_leave_span;
    parser.text = plain_text;
    md_parse(alerted, (MD_SIZE)strlen(alerted), &parser, &ctx);

    g_string_free(ctx.math_buf, TRUE);
    g_free(alerted);
    g_free(prepared);

    char *result = g_string_free(ctx.out, FALSE);
    char *trimmed = g_strstrip(result);
    char *final = g_strdup(trimmed);
    g_free(result);
    return final;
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
    render_markdown_with_details(view, markdown);
}
