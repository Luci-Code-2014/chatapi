CC         := gcc
SRC_DIR    := src
INC_DIR    := include
OBJ_DIR    := build
PKG_CFLAGS := $(patsubst -I%,-isystem %,$(shell pkg-config --cflags gtk4 json-glib-1.0 libsoup-3.0 md4c gio-2.0))
LIBS       := `pkg-config --libs gtk4 json-glib-1.0 libsoup-3.0 md4c gio-2.0` -lsqlite3 -lm
CFLAGS     := -Wall -Wextra -Werror -Wpedantic -pedantic-errors \
        -Wshadow -Wconversion -Wsign-conversion -Wfloat-conversion \
        -Wformat=2 -Wformat-security -Wformat-overflow -Wformat-truncation \
        -Wcast-qual -Wcast-align -Wpointer-arith -Wwrite-strings \
        -Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition \
        -Wmissing-declarations -Wredundant-decls \
        -Wnull-dereference -Warray-bounds -Wstringop-overflow \
        -Wstringop-truncation -Wsizeof-pointer-memaccess \
        -Wuninitialized -Wmaybe-uninitialized -Wunused \
        -Wunused-but-set-variable -Wunused-result \
        -Wswitch -Wswitch-enum -Wswitch-default -Wimplicit-fallthrough \
        -Wparentheses -Wmisleading-indentation -Wsequence-point \
        -Wduplicated-cond -Wduplicated-branches -Wlogical-op \
        -Wtautological-compare -Wbool-compare -Wbool-operation \
        -Wdouble-promotion -Wfloat-equal -Wundef \
        -Wmissing-braces -Wmissing-field-initializers -Woverride-init \
        -Wvla -Wmain -Wcomment -Wtrigraphs -Wmultichar -Woverflow \
        -Wshift-count-overflow -Wshift-negative-value -Wshift-overflow \
        -Wstrict-aliasing -Wattributes -Wpragmas -Wunknown-pragmas \
        -Wimplicit -Wimplicit-int -Wimplicit-function-declaration \
        -Iinclude $(PKG_CFLAGS)
SRCS       := $(shell find $(SRC_DIR) -name '*.c')
OBJS  	   := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))
RESOURCE_XML := resources/chatapi.gresource.xml
RESOURCE_C := $(OBJ_DIR)/resources.c
RESOURCE_O := $(OBJ_DIR)/resources.o
OBJS       += $(RESOURCE_O)
TARGET 	   := $(OBJ_DIR)/chatapi

all: $(TARGET)

$(RESOURCE_C): $(RESOURCE_XML) resources/style.css resources/languages/zh.json resources/languages/en.json | $(OBJ_DIR)
	glib-compile-resources --generate-source --sourcedir=resources --target=$@ $(RESOURCE_XML)

$(RESOURCE_O): $(RESOURCE_C) | $(OBJ_DIR)
	$(CC) $(CFLAGS) -Wno-overlength-strings -c $(RESOURCE_C) -o $@

$(TARGET): $(OBJS) resources/style.css
	$(CC) $(OBJS) -o $@ $(LIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf $(OBJ_DIR)

.PHONY: all run clean
