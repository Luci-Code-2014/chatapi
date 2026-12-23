#include "latex.h"
#include <string.h>
#include <ctype.h>

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
} LatexParser;

typedef struct {
    const char *name;
    const char *unicode;
} LatexSymbol;

static const LatexSymbol latex_symbols[] = {
    {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"},
    {"epsilon", "ε"}, {"varepsilon", "ϵ"}, {"zeta", "ζ"}, {"eta", "η"},
    {"theta", "θ"}, {"vartheta", "ϑ"}, {"iota", "ι"}, {"kappa", "κ"},
    {"lambda", "λ"}, {"mu", "μ"}, {"nu", "ν"}, {"xi", "ξ"},
    {"pi", "π"}, {"varpi", "ϖ"}, {"rho", "ρ"}, {"sigma", "σ"},
    {"varsigma", "ς"}, {"tau", "τ"}, {"upsilon", "υ"}, {"phi", "φ"},
    {"varphi", "ϕ"}, {"chi", "χ"}, {"psi", "ψ"}, {"omega", "ω"},
    {"Gamma", "Γ"}, {"Delta", "Δ"}, {"Theta", "Θ"}, {"Lambda", "Λ"},
    {"Xi", "Ξ"}, {"Pi", "Π"}, {"Sigma", "Σ"}, {"Upsilon", "Υ"},
    {"Phi", "Φ"}, {"Psi", "Ψ"}, {"Omega", "Ω"},
    {"times", "×"}, {"div", "÷"}, {"cdot", "·"}, {"pm", "±"},
    {"mp", "∓"}, {"le", "≤"}, {"leq", "≤"}, {"ge", "≥"},
    {"geq", "≥"}, {"ne", "≠"}, {"neq", "≠"}, {"approx", "≈"},
    {"equiv", "≡"}, {"sim", "∼"}, {"simeq", "≃"}, {"cong", "≅"},
    {"propto", "∝"}, {"infty", "∞"}, {"in", "∈"}, {"notin", "∉"},
    {"ni", "∋"}, {"subset", "⊂"}, {"supset", "⊃"}, {"subseteq", "⊆"},
    {"supseteq", "⊇"}, {"cup", "∪"}, {"cap", "∩"}, {"emptyset", "∅"},
    {"varnothing", "∅"}, {"forall", "∀"}, {"exists", "∃"}, {"nexists", "∄"},
    {"partial", "∂"}, {"nabla", "∇"}, {"sum", "∑"}, {"prod", "∏"},
    {"int", "∫"}, {"oint", "∮"}, {"angle", "∠"}, {"perp", "⊥"},
    {"parallel", "∥"}, {"to", "→"}, {"rightarrow", "→"}, {"leftarrow", "←"},
    {"leftrightarrow", "↔"}, {"Rightarrow", "⇒"}, {"Leftarrow", "⇐"},
    {"Leftrightarrow", "⇔"}, {"mapsto", "↦"}, {"uparrow", "↑"},
    {"downarrow", "↓"}, {"dots", "…"}, {"ldots", "…"}, {"cdots", "⋯"},
    {"vdots", "⋮"}, {"ddots", "⋱"}, {"therefore", "∴"}, {"because", "∵"},
    {"degree", "°"}, {"prime", "′"}, {"ell", "ℓ"}, {"hbar", "ℏ"},
    {"Re", "ℜ"}, {"Im", "ℑ"}, {"infty", "∞"},
    {NULL, NULL}
};

static const char *latex_operators[] = {
    "sin", "cos", "tan", "cot", "sec", "csc", "arcsin", "arccos", "arctan",
    "sinh", "cosh", "tanh", "log", "ln", "lg", "exp", "lim", "max", "min",
    "sup", "inf", "det", "dim", "ker", "deg", "gcd", "arg", "Pr", NULL
};

static void append_escaped_markup(GString *out, const char *text, size_t len) {
    char *tmp = g_strndup(text, len);
    char *escaped = g_markup_escape_text(tmp, -1);
    g_string_append(out, escaped);
    g_free(escaped);
    g_free(tmp);
}

static void latex_parse_into(LatexParser *p, GString *out, gboolean text_mode, char stop_char);

static char *parse_atom(LatexParser *p, gboolean text_mode);

static void skip_spaces(LatexParser *p) {
    while (p->pos < p->len && g_ascii_isspace(p->src[p->pos])) p->pos++;
}

static char *parse_group_contents(LatexParser *p, gboolean text_mode) {
    GString *out = g_string_new(NULL);
    if (p->pos < p->len && p->src[p->pos] == '{') {
        p->pos++;
        latex_parse_into(p, out, text_mode, '}');
    } else {
        char *atom = parse_atom(p, text_mode);
        g_string_append(out, atom);
        g_free(atom);
    }
    return g_string_free(out, FALSE);
}

static char *parse_optional_bracket(LatexParser *p, gboolean text_mode) {
    skip_spaces(p);
    if (p->pos >= p->len || p->src[p->pos] != '[') return NULL;
    p->pos++;
    GString *out = g_string_new(NULL);
    latex_parse_into(p, out, text_mode, ']');
    return g_string_free(out, FALSE);
}

static char *read_braced_raw(LatexParser *p) {
    skip_spaces(p);
    if (p->pos >= p->len || p->src[p->pos] != '{') return g_strdup("");
    p->pos++;
    size_t start = p->pos;
    int depth = 1;
    while (p->pos < p->len && depth > 0) {
        char c = p->src[p->pos++];
        if (c == '{') depth++;
        else if (c == '}') depth--;
    }
    size_t end = p->pos > start ? p->pos - 1 : start;
    return g_strndup(p->src + start, end - start);
}

static char *parse_command(LatexParser *p, gboolean text_mode) {
    (void)text_mode;
    if (p->pos >= p->len) return g_strdup("");
    char c = p->src[p->pos];
    if (!g_ascii_isalpha(c)) {
        p->pos++;
        if (c == '\\') return g_strdup("\n");
        if (c == ',' || c == ';' || c == ':' || c == '!' || c == ' ') return g_strdup(" ");
        if (c == '|') return g_strdup("‖");
        if (c == '{' || c == '}' || c == '%' || c == '_' || c == '&' || c == '#') {
            char tmp[2] = { c, 0 };
            return g_strdup(tmp);
        }
        char tmp[2] = { c, 0 };
        return g_strdup(tmp);
    }

    size_t start = p->pos;
    while (p->pos < p->len && g_ascii_isalpha(p->src[p->pos])) p->pos++;
    char *name = g_strndup(p->src + start, p->pos - start);
    if (p->pos < p->len && p->src[p->pos] == '*') p->pos++;

    if (strcmp(name, "frac") == 0 || strcmp(name, "dfrac") == 0 || strcmp(name, "tfrac") == 0) {
        char *num = parse_group_contents(p, FALSE);
        char *den = parse_group_contents(p, FALSE);
        char *result = g_strdup_printf("(%s)/(%s)", num, den);
        g_free(name); g_free(num); g_free(den);
        return result;
    }
    if (strcmp(name, "sqrt") == 0) {
        char *index = parse_optional_bracket(p, FALSE);
        char *arg = parse_group_contents(p, FALSE);
        char *result = index
            ? g_strdup_printf("<sup>%s</sup>√(%s)", index, arg)
            : g_strdup_printf("√(%s)", arg);
        g_free(name); g_free(index); g_free(arg);
        return result;
    }
    if (strcmp(name, "mathbf") == 0 || strcmp(name, "textbf") == 0 ||
        strcmp(name, "bf") == 0 || strcmp(name, "boldsymbol") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        char *result = g_strdup_printf("<b>%s</b>", arg);
        g_free(name); g_free(arg);
        return result;
    }
    if (strcmp(name, "mathit") == 0 || strcmp(name, "textit") == 0 || strcmp(name, "emph") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        char *result = g_strdup_printf("<i>%s</i>", arg);
        g_free(name); g_free(arg);
        return result;
    }
    if (strcmp(name, "mathrm") == 0 || strcmp(name, "text") == 0 ||
        strcmp(name, "textrm") == 0 || strcmp(name, "mbox") == 0 ||
        strcmp(name, "operatorname") == 0) {
        char *arg = parse_group_contents(p, TRUE);
        g_free(name);
        return arg;
    }
    if (strcmp(name, "mathbb") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        GString *out = g_string_new(NULL);
        const char *map_from = "RNZQCHP";
        const char *map_to[] = { "ℝ", "ℕ", "ℤ", "ℚ", "ℂ", "ℍ", "ℙ" };
        for (const char *s = arg; *s;) {
            if (*s == '/' || *s == '<' || *s == '>') {
                append_escaped_markup(out, s, 1);
                s++;
                continue;
            }
            gboolean mapped = FALSE;
            for (int i = 0; map_from[i]; i++) {
                if (*s == map_from[i]) {
                    g_string_append(out, map_to[i]);
                    s++;
                    mapped = TRUE;
                    break;
                }
            }
            if (!mapped) {
                g_string_append_c(out, *s);
                s++;
            }
        }
        g_free(name); g_free(arg);
        return g_string_free(out, FALSE);
    }
    if (strcmp(name, "overline") == 0 || strcmp(name, "bar") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        char *result = g_strdup_printf("<u>%s</u>", arg);
        g_free(name); g_free(arg);
        return result;
    }
    if (strcmp(name, "underline") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        char *result = g_strdup_printf("<u>%s</u>", arg);
        g_free(name); g_free(arg);
        return result;
    }
    if (strcmp(name, "hat") == 0 || strcmp(name, "widehat") == 0 ||
        strcmp(name, "bar") == 0 || strcmp(name, "vec") == 0 ||
        strcmp(name, "tilde") == 0 || strcmp(name, "dot") == 0 ||
        strcmp(name, "ddot") == 0) {
        char *arg = parse_group_contents(p, FALSE);
        const char *comb = "";
        if (strcmp(name, "hat") == 0 || strcmp(name, "widehat") == 0) comb = "\xCC\x82";
        else if (strcmp(name, "bar") == 0) comb = "\xCC\x84";
        else if (strcmp(name, "vec") == 0) comb = "\xE2\x83\x97";
        else if (strcmp(name, "tilde") == 0) comb = "\xCC\x83";
        else if (strcmp(name, "dot") == 0) comb = "\xCC\x87";
        else if (strcmp(name, "ddot") == 0) comb = "\xCC\x88";
        char *result = g_strdup_printf("%s%s", arg, comb);
        g_free(name); g_free(arg);
        return result;
    }
    if (strcmp(name, "left") == 0 || strcmp(name, "right") == 0) {
        skip_spaces(p);
        if (p->pos < p->len) {
            if (p->src[p->pos] == '\\') {
                p->pos++;
                char *sub = parse_command(p, FALSE);
                if (strcmp(sub, "\n") == 0) { g_free(sub); sub = g_strdup(""); }
                g_free(name);
                return sub;
            }
            char d = p->src[p->pos++];
            char *result = (d == '.') ? g_strdup("") : g_strndup(&d, 1);
            g_free(name);
            return result;
        }
        g_free(name);
        return g_strdup("");
    }
    if (strcmp(name, "begin") == 0) {
        char *env = read_braced_raw(p);
        char *needle = g_strdup_printf("\\end{%s}", env);
        const char *rest = p->src + p->pos;
        size_t rest_len = p->len - p->pos;
        const char *end_pos = g_strstr_len(rest, (gssize)rest_len, needle);
        if (!end_pos) {
            g_free(name); g_free(env); g_free(needle);
            return g_strdup("");
        }
        size_t inner_len = (size_t)(end_pos - rest);
        LatexParser sub = { rest, inner_len, 0 };
        GString *inner = g_string_new(NULL);
        latex_parse_into(&sub, inner, FALSE, 0);
        p->pos += inner_len + strlen(needle);

        const char *left = "";
        const char *right = "";
        if (strcmp(env, "pmatrix") == 0) { left = "("; right = ")"; }
        else if (strcmp(env, "bmatrix") == 0) { left = "["; right = "]"; }
        else if (strcmp(env, "vmatrix") == 0) { left = "|"; right = "|"; }
        else if (strcmp(env, "Vmatrix") == 0) { left = "‖"; right = "‖"; }
        else if (strcmp(env, "Bmatrix") == 0) { left = "{"; right = "}"; }
        char *result = g_strdup_printf("%s%s%s", left, inner->str, right);
        g_free(name); g_free(env); g_free(needle);
        g_string_free(inner, TRUE);
        return result;
    }
    if (strcmp(name, "end") == 0) {
        g_free(read_braced_raw(p));
        g_free(name);
        return g_strdup("");
    }
    if (strcmp(name, "quad") == 0 || strcmp(name, "qquad") == 0) {
        g_free(name);
        return g_strdup("  ");
    }

    for (int i = 0; latex_symbols[i].name; i++) {
        if (strcmp(name, latex_symbols[i].name) == 0) {
            char *result = g_strdup(latex_symbols[i].unicode);
            g_free(name);
            return result;
        }
    }
    for (int i = 0; latex_operators[i]; i++) {
        if (strcmp(name, latex_operators[i]) == 0) {
            char *result = g_strdup(latex_operators[i]);
            g_free(name);
            return result;
        }
    }

    char *result = g_strdup(name);
    g_free(name);
    return result;
}

static char *parse_atom(LatexParser *p, gboolean text_mode) {
    if (p->pos >= p->len) return g_strdup("");
    char c = p->src[p->pos];
    if (c == '{') {
        p->pos++;
        GString *out = g_string_new(NULL);
        latex_parse_into(p, out, text_mode, '}');
        return g_string_free(out, FALSE);
    }
    if (c == '\\') {
        p->pos++;
        return parse_command(p, text_mode);
    }
    p->pos++;
    if (c == '~') return g_strdup(" ");
    if (c == '&') return g_strdup("  ");
    GString *out = g_string_new(NULL);
    append_escaped_markup(out, &c, 1);
    return g_string_free(out, FALSE);
}

static void latex_parse_into(LatexParser *p, GString *out, gboolean text_mode, char stop_char) {
    while (p->pos < p->len) {
        char c = p->src[p->pos];
        if (stop_char && c == stop_char) {
            p->pos++;
            break;
        }
        if (c == '}') {
            p->pos++;
            continue;
        }
        if (g_ascii_isspace(c)) {
            while (p->pos < p->len && g_ascii_isspace(p->src[p->pos])) p->pos++;
            if (out->len > 0 && out->str[out->len - 1] != ' ') g_string_append_c(out, ' ');
            continue;
        }
        if (c == '\\') {
            p->pos++;
            char *cmd = parse_command(p, text_mode);
            g_string_append(out, cmd);
            g_free(cmd);
            continue;
        }
        if (c == '^' || c == '_') {
            p->pos++;
            skip_spaces(p);
            char *atom = parse_atom(p, FALSE);
            g_string_append(out, c == '^' ? "<sup>" : "<sub>");
            g_string_append(out, atom);
            g_string_append(out, c == '^' ? "</sup>" : "</sub>");
            g_free(atom);
            continue;
        }
        if (c == '{') {
            p->pos++;
            latex_parse_into(p, out, text_mode, '}');
            continue;
        }
        if (c == '&') {
            p->pos++;
            g_string_append(out, "  ");
            continue;
        }
        if (c == '~') {
            p->pos++;
            g_string_append_c(out, ' ');
            continue;
        }
        p->pos++;
        append_escaped_markup(out, &c, 1);
    }
}

char *latex_to_pango_markup(const char *latex, gboolean display) {
    if (!latex || !*latex) return g_strdup("");
    LatexParser parser = { latex, strlen(latex), 0 };
    GString *out = g_string_new(NULL);
    latex_parse_into(&parser, out, FALSE, 0);

    const char *open = display
        ? "<span foreground=\"#e4d8ff\" font_weight=\"bold\">"
        : "<span foreground=\"#e4d8ff\">";
    char *result = g_strdup_printf("%s%s</span>", open, out->str);
    g_string_free(out, TRUE);
    return result;
}
