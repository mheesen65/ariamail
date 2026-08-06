#pragma once

// Thin wrappers around GLib's structured logging so every message is tagged
// "ariamail". g_debug output is suppressed unless G_MESSAGES_DEBUG contains
// "ariamail" or "all"; the others always surface.
#include <glib.h>

#define ARIA_INFO(...)  g_message("[ariamail] " __VA_ARGS__)
#define ARIA_WARN(...)   g_warning("[ariamail] " __VA_ARGS__)
#define ARIA_ERR(...)    g_critical("[ariamail] " __VA_ARGS__)
#define ARIA_DEBUG(...)  g_debug("[ariamail] " __VA_ARGS__)