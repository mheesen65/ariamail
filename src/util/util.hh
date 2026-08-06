#pragma once

#include <ctime>
#include <string>
#include <vector>

namespace aria::util {

std::string trim(const std::string& s);
std::string trim_left(const std::string& s);
std::string to_lower(const std::string& s);

bool starts_with(const std::string& s, const std::string& prefix);
bool ends_with(const std::string& s, const std::string& suffix);

std::vector<std::string> split(const std::string& s, char delim);

// Guarantee a valid UTF-8 string (invalid bytes become U+FFFD). Pango and GTK
// require valid UTF-8 in text buffers, so everything destined for the UI is
// passed through this.
std::string ensure_valid_utf8(const std::string& s);

// Convert bytes in the given charset to UTF-8 via iconv (GLib). Tries a strict
// conversion first, then a lossy one with '?' replacement, and finally
// validate_utf8's the raw bytes. Never throws.
std::string to_utf8(const std::string& bytes, const std::string& charset);

// Decode RFC 2047 "encoded words" (=?charset?B?...?= / =?charset?Q?...?=) in
// header text such as subjects and display names. Plain text between encoded
// words is left untouched. Used everywhere a header value is shown.
std::string decode_encoded_words(const std::string& s);

// Build a UTC time_t from broken-down calendar fields and a zone offset (in
// seconds, positive east of UTC), as the IMAP/mime date parsers give us. Uses
// timegm so the fields are read as UTC, then the offset is subtracted. Returns
// 0 for out-of-range inputs.
time_t mktime_utc(int day, int month, int year, int hour, int minute,
                   int second, int zone_seconds);

// Reduce an HTML fragment to a readable plain-text transcript for the screen
// reader: drop <script>/<style>, turn block elements into newlines, decode the
// common named and numeric entities, collapse whitespace. Aria Mail never
// renders HTML, so this only needs to be readable, not pixel-perfect.
std::string html_to_text(const std::string& html);

// "Mon 06 Aug 14:30" for the message list; the locale full date+time for the
// message view.
std::string format_date_short(time_t t);
std::string format_date_full(time_t t);

std::string human_size(unsigned long long bytes);

// std::stoi that returns a fallback instead of throwing on bad input.
int parse_int(const std::string& s, int fallback);

}  // namespace aria::util