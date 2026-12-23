#include "emoji.h"
#include <string.h>

typedef struct {
    const char *name;
    const char *emoji;
} EmojiShortcode;

static const EmojiShortcode emoji_table[] = {
    {"smile", "😄"}, {"grin", "😁"}, {"joy", "😂"}, {"laughing", "😆"},
    {"wink", "😉"}, {"blush", "😊"}, {"heart_eyes", "😍"}, {"kissing_heart", "😘"},
    {"thinking", "🤔"}, {"neutral_face", "😐"}, {"expressionless", "😑"}, {"sunglasses", "😎"},
    {"sweat_smile", "😅"}, {"rofl", "🤣"}, {"cry", "😢"}, {"sob", "😭"},
    {"angry", "😠"}, {"rage", "😡"}, {"scream", "😱"}, {"sleepy", "😪"},
    {"mask", "😷"}, {"thumbsup", "👍"}, {"+1", "👍"}, {"thumbsdown", "👎"},
    {"-1", "👎"}, {"clap", "👏"}, {"wave", "👋"}, {"pray", "🙏"},
    {"muscle", "💪"}, {"ok_hand", "👌"}, {"point_right", "👉"}, {"point_left", "👈"},
    {"point_up", "☝️"}, {"point_down", "👇"}, {"raised_hands", "🙌"}, {"handshake", "🤝"},
    {"heart", "❤️"}, {"broken_heart", "💔"}, {"blue_heart", "💙"}, {"green_heart", "💚"},
    {"yellow_heart", "💛"}, {"purple_heart", "💜"}, {"orange_heart", "🧡"}, {"white_heart", "🤍"},
    {"black_heart", "🖤"}, {"fire", "🔥"}, {"star", "⭐"}, {"sparkles", "✨"},
    {"zap", "⚡"}, {"rainbow", "🌈"}, {"sunny", "☀️"}, {"cloud", "☁️"},
    {"umbrella", "☔"}, {"snowflake", "❄️"}, {"snowman", "⛄"}, {"coffee", "☕"},
    {"tea", "🍵"}, {"beer", "🍺"}, {"cake", "🍰"}, {"pizza", "🍕"},
    {"apple", "🍎"}, {"cat", "🐱"}, {"dog", "🐶"}, {"mouse", "🐭"},
    {"bear", "🐻"}, {"panda_face", "🐼"}, {"fox_face", "🦊"}, {"rabbit", "🐰"},
    {"frog", "🐸"}, {"monkey", "🐒"}, {"penguin", "🐧"}, {"bird", "🐦"},
    {"fish", "🐟"}, {"whale", "🐳"}, {"unicorn", "🦄"}, {"rocket", "🚀"},
    {"airplane", "✈️"}, {"car", "🚗"}, {"house", "🏠"}, {"computer", "💻"},
    {"phone", "📱"}, {"email", "📧"}, {"lock", "🔒"}, {"key", "🔑"},
    {"bulb", "💡"}, {"hammer", "🔨"}, {"wrench", "🔧"}, {"gear", "⚙️"},
    {"link", "🔗"}, {"paperclip", "📎"}, {"pencil", "📝"}, {"memo", "📝"},
    {"book", "📖"}, {"books", "📚"}, {"bookmark", "🔖"}, {"chart", "📊"},
    {"bell", "🔔"}, {"warning", "⚠️"}, {"no_entry", "⛔"}, {"check", "✔️"},
    {"white_check_mark", "✅"}, {"heavy_check_mark", "✔️"}, {"x", "❌"},
    {"heavy_multiplication_x", "✖️"}, {"question", "❓"}, {"exclamation", "❗"},
    {"100", "💯"}, {"ok", "🆗"}, {"top", "🔝"}, {"cool", "🆒"},
    {"tada", "🎉"}, {"gift", "🎁"}, {"trophy", "🏆"}, {"medal", "🏅"},
    {"eyes", "👀"}, {"brain", "🧠"}, {"bug", "🐛"}, {"package", "📦"},
    {"folder", "📁"}, {"file", "📄"}, {"clipboard", "📋"}, {"calendar", "📅"},
    {"clock", "🕒"}, {"hourglass", "⌛"}, {"moon", "🌙"}, {"earth_asia", "🌏"},
    {"crown", "👑"}, {"gem", "💎"}, {"money", "💰"}, {"coffee", "☕"},
    {NULL, NULL}
};

const char *emoji_from_shortcode(const char *name, gsize len) {
    if (!name || len == 0) return NULL;
    for (int i = 0; emoji_table[i].name; i++) {
        if (strlen(emoji_table[i].name) == len &&
            strncmp(emoji_table[i].name, name, len) == 0) {
            return emoji_table[i].emoji;
        }
    }
    return NULL;
}
