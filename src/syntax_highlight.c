#include "syntax_highlight.h"
#include <glib.h>
#include <string.h>

typedef enum {
    LANG_GENERIC = 0,
    LANG_C,
    LANG_JS,
    LANG_PYTHON,
    LANG_SHELL,
    LANG_RUBY,
    LANG_SQL,
    LANG_HTML,
    LANG_CSS,
    LANG_JSON,
    LANG_YAML,
    LANG_MARKDOWN,
    LANG_DIFF,
    LANG_MERMAID,
    LANG_COUNT
} LangKind;

static GRegex *regex_cache[LANG_COUNT] = {0};
static GHashTable *keyword_cache = NULL;

static const char *keyword_list_for(LangKind kind) {
    switch (kind) {
        case LANG_C:
            return "auto break case char const continue default do double else enum extern float for goto if inline int long register return short signed sizeof static struct switch typedef union unsigned void volatile while "
                   "bool true false null nullptr class public private protected virtual override final abstract interface extends implements new delete try catch throw throws finally namespace using template typename friend operator this super import package var let function async await yield export from as typeof instanceof in dynamic def lambda pass elif except raise with global nonlocal assert del "
                   "fn mut impl trait pub mod match loop where crate use self Self type "
                   "func defer go chan select range map "
                   "String byte sbyte short ushort uint ulong decimal object "
                   "val fun when object companion data sealed open internal lateinit suspend "
                   "let unsafe";
        case LANG_JS:
            return "break case catch class const continue debugger default delete do else export extends finally for function if import in instanceof let new return super switch this throw try typeof var void while with yield async await static get set of from true false null undefined interface type enum namespace declare public private protected readonly abstract implements require module";
        case LANG_PYTHON:
            return "False None True and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass raise return try while with yield match case self";
        case LANG_SHELL:
            return "if then else elif fi for while until do done case esac function select in local export readonly declare typeset unset shift return exit break continue source alias trap set eval exec test true false";
        case LANG_RUBY:
            return "alias and begin break case class def defined do else elsif end ensure false for if in module next nil not or redo rescue retry return self super then true undef unless until when while yield require include extend attr_accessor attr_reader attr_writer";
        case LANG_SQL:
            return "select from where insert into values update set delete create alter drop table index view trigger procedure function database schema join left right inner outer full cross on group by order having limit offset union all distinct as and or not null is in like between exists case when then else end primary key foreign references unique constraint default check asc desc count sum avg min max coalesce cast";
        case LANG_JSON:
        case LANG_YAML:
            return "true false null yes no on off";
        case LANG_MERMAID:
            return "graph flowchart sequenceDiagram classDiagram stateDiagram erDiagram gantt pie journey mindmap subgraph end participant actor Note loop alt else opt par and classDef style click linkSection direction TB TD BT RL LR";
        default:
            return "if else for while do switch case break continue return class struct enum interface public private protected static const let var function def import from export new delete try catch finally throw true false null nullptr void int float double char bool string";
    }
}

static GHashTable *keywords_for(LangKind kind) {
    if (!keyword_cache) {
        keyword_cache = g_hash_table_new(g_direct_hash, g_direct_equal);
    }
    GHashTable *set = g_hash_table_lookup(keyword_cache, GINT_TO_POINTER(kind));
    if (set) return set;

    set = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char **words = g_strsplit(keyword_list_for(kind), " ", -1);
    for (int i = 0; words[i]; i++) {
        if (!*words[i]) continue;
        char *word = (kind == LANG_SQL) ? g_ascii_strdown(words[i], -1) : g_strdup(words[i]);
        g_hash_table_add(set, word);
    }
    g_strfreev(words);
    g_hash_table_insert(keyword_cache, GINT_TO_POINTER(kind), set);
    return set;
}

static LangKind detect_language(const char *lang) {
    if (!lang || !*lang) return LANG_GENERIC;
    char *l = g_ascii_strdown(lang, -1);
    g_strstrip(l);
    LangKind kind = LANG_GENERIC;

    if (!strcmp(l, "c") || !strcmp(l, "cpp") || !strcmp(l, "c++") || !strcmp(l, "cc") ||
        !strcmp(l, "cxx") || !strcmp(l, "h") || !strcmp(l, "hpp") || !strcmp(l, "objc") ||
        !strcmp(l, "java") || !strcmp(l, "kotlin") || !strcmp(l, "kt") ||
        !strcmp(l, "scala") || !strcmp(l, "groovy") || !strcmp(l, "swift") ||
        !strcmp(l, "dart") || !strcmp(l, "cs") || !strcmp(l, "csharp") || !strcmp(l, "c#") ||
        !strcmp(l, "php") || !strcmp(l, "go") || !strcmp(l, "golang") ||
        !strcmp(l, "rust") || !strcmp(l, "rs")) {
        kind = LANG_C;
    } else if (!strcmp(l, "js") || !strcmp(l, "javascript") || !strcmp(l, "ts") ||
               !strcmp(l, "typescript") || !strcmp(l, "jsx") || !strcmp(l, "tsx") ||
               !strcmp(l, "mjs") || !strcmp(l, "cjs")) {
        kind = LANG_JS;
    } else if (!strcmp(l, "py") || !strcmp(l, "python") || !strcmp(l, "python3")) {
        kind = LANG_PYTHON;
    } else if (!strcmp(l, "sh") || !strcmp(l, "bash") || !strcmp(l, "zsh") ||
               !strcmp(l, "fish") || !strcmp(l, "shell") || !strcmp(l, "console")) {
        kind = LANG_SHELL;
    } else if (!strcmp(l, "rb") || !strcmp(l, "ruby")) {
        kind = LANG_RUBY;
    } else if (!strcmp(l, "sql") || !strcmp(l, "mysql") || !strcmp(l, "postgres") ||
               !strcmp(l, "postgresql") || !strcmp(l, "sqlite")) {
        kind = LANG_SQL;
    } else if (!strcmp(l, "html") || !strcmp(l, "xml") || !strcmp(l, "svg") ||
               !strcmp(l, "xhtml") || !strcmp(l, "vue")) {
        kind = LANG_HTML;
    } else if (!strcmp(l, "css") || !strcmp(l, "scss") || !strcmp(l, "sass") ||
               !strcmp(l, "less")) {
        kind = LANG_CSS;
    } else if (!strcmp(l, "json") || !strcmp(l, "jsonc")) {
        kind = LANG_JSON;
    } else if (!strcmp(l, "yaml") || !strcmp(l, "yml") || !strcmp(l, "toml") ||
               !strcmp(l, "ini") || !strcmp(l, "conf") || !strcmp(l, "dockerfile") ||
               !strcmp(l, "makefile")) {
        kind = LANG_YAML;
    } else if (!strcmp(l, "md") || !strcmp(l, "markdown")) {
        kind = LANG_MARKDOWN;
    } else if (!strcmp(l, "diff") || !strcmp(l, "patch")) {
        kind = LANG_DIFF;
    } else if (!strcmp(l, "mermaid")) {
        kind = LANG_MERMAID;
    }
    g_free(l);
    return kind;
}

static const char *comment_pattern_for(LangKind kind) {
    switch (kind) {
        case LANG_PYTHON:
        case LANG_SHELL:
        case LANG_RUBY:
        case LANG_YAML:
            return "#[^\\n]*";
        case LANG_SQL:
            return "--[^\\n]*|/\\*[\\s\\S]*?\\*/";
        case LANG_HTML:
            return "<!--[\\s\\S]*?-->";
        case LANG_CSS:
            return "/\\*[\\s\\S]*?\\*/";
        case LANG_C:
        case LANG_JS:
            return "//[^\\n]*|/\\*[\\s\\S]*?\\*/";
        case LANG_JSON:
            return "(?!x)x";
        default:
            return "//[^\\n]*|/\\*[\\s\\S]*?\\*/|#[^\\n]*";
    }
}

static const char *string_pattern_for(LangKind kind) {
    if (kind == LANG_PYTHON) {
        return "\"\"\"(?:\\\\.|[^\\\\])*?\"\"\"|'''(?:\\\\.|[^\\\\])*?'''|"
               "\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'";
    }
    if (kind == LANG_JS || kind == LANG_C || kind == LANG_SHELL ||
        kind == LANG_CSS || kind == LANG_GENERIC || kind == LANG_MARKDOWN) {
        return "\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'|`(?:\\\\.|[^`\\\\])*`";
    }
    if (kind == LANG_JSON) {
        return "\"(?:\\\\.|[^\"\\\\])*\"";
    }
    return "\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'";
}

static const char *extra_pattern_for(LangKind kind) {
    switch (kind) {
        case LANG_C:
            return "(?m)^[ \\t]*#[^\\n]*";
        case LANG_CSS:
            return "#[0-9a-fA-F]{3,8}\\b";
        case LANG_HTML:
            return "</?[A-Za-z][A-Za-z0-9:-]*";
        default:
            return "(?!x)x";
    }
}

static GRegex *regex_for(LangKind kind) {
    if (regex_cache[kind]) return regex_cache[kind];

    const char *comment = comment_pattern_for(kind);
    const char *string = string_pattern_for(kind);
    const char *number = "\\b(?:0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?[fFlLuU]*)\\b";
    const char *extra = extra_pattern_for(kind);
    const char *ident = (kind == LANG_HTML)
        ? "[A-Za-z_:][A-Za-z0-9_:.-]*"
        : "[A-Za-z_$][A-Za-z0-9_$]*";
    const char *ident_extra = (kind == LANG_HTML) ? "" : "";

    char *pattern = g_strdup_printf("(%s)|(%s)|(%s)|(%s)|(%s)%s",
                                    comment, string, number, ident, extra, ident_extra);
    GError *error = NULL;
    GRegex *re = g_regex_new(pattern, G_REGEX_OPTIMIZE, 0, &error);
    if (!re) {
        if (error) g_error_free(error);
        char *fallback = g_strdup_printf("(%s)|(%s)|(%s)|(%s)|(?!x)x",
                                         comment, string, number, ident);
        re = g_regex_new(fallback, G_REGEX_OPTIMIZE, 0, NULL);
        g_free(fallback);
    }
    g_free(pattern);
    regex_cache[kind] = re;
    return re;
}

static PangoAttribute *foreground_rgb(guint32 rgb) {
    guint16 r = (guint16)(((rgb >> 16) & 0xff) * 0x101);
    guint16 g = (guint16)(((rgb >> 8) & 0xff) * 0x101);
    guint16 b = (guint16)((rgb & 0xff) * 0x101);
    return pango_attr_foreground_new(r, g, b);
}

static void add_color(PangoAttrList *attrs, gint start, gint end, guint32 rgb) {
    if (start < 0 || end <= start) return;
    PangoAttribute *attr = foreground_rgb(rgb);
    attr->start_index = (guint)start;
    attr->end_index = (guint)end;
    pango_attr_list_insert(attrs, attr);
}

static void add_italic(PangoAttrList *attrs, gint start, gint end) {
    if (start < 0 || end <= start) return;
    PangoAttribute *attr = pango_attr_style_new(PANGO_STYLE_ITALIC);
    attr->start_index = (guint)start;
    attr->end_index = (guint)end;
    pango_attr_list_insert(attrs, attr);
}

static gboolean is_all_upper_word(const char *word) {
    if (!word || !*word) return FALSE;
    gboolean has_letter = FALSE;
    for (const char *p = word; *p; p++) {
        if (g_ascii_isalpha(*p)) {
            has_letter = TRUE;
            if (g_ascii_islower(*p)) return FALSE;
        }
    }
    return has_letter;
}

static gint next_nonspace_index(const char *code, gint from, gint len) {
    for (gint i = from; i < len; i++) {
        char c = code[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return i;
    }
    return -1;
}

static PangoAttrList *diff_highlight_attributes(const char *code) {
    PangoAttrList *attrs = pango_attr_list_new();
    const char *p = code;
    while (*p) {
        const char *line_start = p;
        const char *nl = strchr(p, '\n');
        gint end = nl ? (gint)(nl - code) : (gint)strlen(code);
        gint start = (gint)(line_start - code);
        guint32 color = 0;
        if (strncmp(p, "+++", 3) == 0 || strncmp(p, "---", 3) == 0) {
            color = 0x79c0ff;
        } else if (strncmp(p, "@@", 2) == 0) {
            color = 0x79c0ff;
        } else if (p[0] == '+') {
            color = 0x3fb950;
        } else if (p[0] == '-') {
            color = 0xff7b72;
        } else if (strncmp(p, "diff ", 5) == 0 || strncmp(p, "index ", 6) == 0) {
            color = 0x8b949e;
        }
        if (color) add_color(attrs, start, end, color);
        if (!nl) break;
        p = nl + 1;
    }
    return attrs;
}

PangoAttrList *syntax_highlight_attributes(const char *code, const char *lang) {
    PangoAttrList *attrs = pango_attr_list_new();
    if (!code || !*code) return attrs;

    LangKind kind = detect_language(lang);
    if (kind == LANG_MARKDOWN) return attrs;
    if (kind == LANG_DIFF) {
        pango_attr_list_unref(attrs);
        return diff_highlight_attributes(code);
    }

    GRegex *re = regex_for(kind);
    if (!re) return attrs;

    GHashTable *keywords = keywords_for(kind);
    const gint len = (gint)strlen(code);
    GMatchInfo *match = NULL;
    g_regex_match(re, code, 0, &match);

    while (match && g_match_info_matches(match)) {
        gint start = -1, end = -1;

        if (g_match_info_fetch_pos(match, 1, &start, &end) && start >= 0 && end > start) {
            add_color(attrs, start, end, 0x6a9955);
            add_italic(attrs, start, end);
        } else if (g_match_info_fetch_pos(match, 2, &start, &end) && start >= 0 && end > start) {
            gboolean is_prop = FALSE;
            if (kind == LANG_JSON) {
                gint next = next_nonspace_index(code, end, len);
                if (next >= 0 && code[next] == ':') is_prop = TRUE;
            }
            add_color(attrs, start, end, is_prop ? 0x9cdcfe : 0xce9178);
        } else if (g_match_info_fetch_pos(match, 3, &start, &end) && start >= 0 && end > start) {
            add_color(attrs, start, end, 0xb5cea8);
        } else if (g_match_info_fetch_pos(match, 4, &start, &end) && start >= 0 && end > start) {
            if (kind == LANG_HTML) {
                gint next = next_nonspace_index(code, end, len);
                if (next >= 0 && code[next] == '=') {
                    add_color(attrs, start, end, 0x9cdcfe);
                }
            } else {
                char *word = g_strndup(code + start, (gsize)(end - start));
                char *lookup = (kind == LANG_SQL) ? g_ascii_strdown(word, -1) : g_strdup(word);
                gboolean is_kw = g_hash_table_contains(keywords, lookup);
                gint next = next_nonspace_index(code, end, len);
                if (is_kw) {
                    add_color(attrs, start, end, 0xc586c0);
                } else if ((kind == LANG_JSON || kind == LANG_YAML || kind == LANG_CSS) &&
                           next >= 0 && code[next] == ':') {
                    add_color(attrs, start, end, 0x9cdcfe);
                } else if (next >= 0 && code[next] == '(') {
                    add_color(attrs, start, end, 0xdcdcaa);
                } else if (g_ascii_isupper(word[0])) {
                    add_color(attrs, start, end, 0x4ec9b0);
                } else if (is_all_upper_word(word) && strlen(word) > 1) {
                    add_color(attrs, start, end, 0x4fc1ff);
                }
                g_free(lookup);
                g_free(word);
            }
        } else if (g_match_info_fetch_pos(match, 5, &start, &end) && start >= 0 && end > start) {
            if (kind == LANG_HTML) {
                add_color(attrs, start, end, 0x569cd6);
            } else if (kind == LANG_CSS) {
                add_color(attrs, start, end, 0xb5cea8);
            } else {
                add_color(attrs, start, end, 0xc586c0);
            }
        }
        g_match_info_next(match, NULL);
    }
    if (match) g_match_info_free(match);
    return attrs;
}
