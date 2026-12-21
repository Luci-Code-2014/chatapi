#ifndef SYNTAX_HIGHLIGHT_H
#define SYNTAX_HIGHLIGHT_H

#include <pango/pango.h>

PangoAttrList *syntax_highlight_attributes(const char *code, const char *lang);

#endif
