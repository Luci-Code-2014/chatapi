CC         := gcc
SRC_DIR    := src
INC_DIR    := include
OBJ_DIR    := build
PKG_CFLAGS := $(patsubst -I%,-isystem %,$(shell pkg-config --cflags gtk4 json-glib-1.0 md4c gio-2.0))
LIBS       := `pkg-config --libs gtk4 json-glib-1.0 libsoup-3.0 md4c gio-2.0` -lsqlite3 -lm
CFLAGS     := -Wall -Wextra -Werror -g -Iinclude `pkg-config --cflags gtk4 json-glib-1.0 libsoup-3.0 md4c gio-2.0`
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
	$(CC) $(CFLAGS) -c $(RESOURCE_C) -o $@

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
