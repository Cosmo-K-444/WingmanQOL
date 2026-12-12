// WingmanQOL minimal JSON value, parser and serializer.
// Independent implementation, no external dependencies.
#pragma once
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wingman {

struct Json {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool boolean = false;
  double number = 0;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;  // insertion order kept

  static Json null() { return Json{}; }
  static Json makeBool(bool b) { Json j; j.type = Type::Bool; j.boolean = b; return j; }
  static Json makeNumber(double n) { Json j; j.type = Type::Number; j.number = n; return j; }
  static Json makeString(std::string s) { Json j; j.type = Type::String; j.str = std::move(s); return j; }
  static Json makeArray() { Json j; j.type = Type::Array; return j; }
  static Json makeObject() { Json j; j.type = Type::Object; return j; }

  bool isObject() const { return type == Type::Object; }
  bool isArray() const { return type == Type::Array; }
  bool isString() const { return type == Type::String; }
  bool isNumber() const { return type == Type::Number; }
  bool isBool() const { return type == Type::Bool; }

  const Json* find(const std::string& key) const {
    if (!isObject()) return nullptr;
    for (auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
  }
  Json* find(const std::string& key) {
    if (!isObject()) return nullptr;
    for (auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
  }
  void set(const std::string& key, Json value) {
    if (!isObject()) { type = Type::Object; obj.clear(); }
    for (auto& kv : obj) if (kv.first == key) { kv.second = std::move(value); return; }
    obj.emplace_back(key, std::move(value));
  }
  std::string getString(const std::string& key, const std::string& dflt = "") const {
    const Json* v = find(key);
    return (v && v->isString()) ? v->str : dflt;
  }
  double getNumber(const std::string& key, double dflt = 0) const {
    const Json* v = find(key);
    return (v && v->isNumber()) ? v->number : dflt;
  }
  bool getBool(const std::string& key, bool dflt = false) const {
    const Json* v = find(key);
    return (v && v->isBool()) ? v->boolean : dflt;
  }
  bool has(const std::string& key) const { return find(key) != nullptr; }
};

inline std::string jsonEscape(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 0x20) {
          const char* hex = "0123456789abcdef";
          out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15];
        } else out += static_cast<char>(c);
    }
  }
  return out;
}

inline std::string jsonSerialize(const Json& j) {
  switch (j.type) {
    case Json::Type::Null: return "null";
    case Json::Type::Bool: return j.boolean ? "true" : "false";
    case Json::Type::Number: {
      if (!std::isfinite(j.number)) return "null";
      if (j.number == std::floor(j.number) && std::fabs(j.number) < 1e15)
        return std::to_string(static_cast<long long>(j.number));
      char buf[40];
      std::snprintf(buf, sizeof(buf), "%.10g", j.number);
      return buf;
    }
    case Json::Type::String: return "\"" + jsonEscape(j.str) + "\"";
    case Json::Type::Array: {
      std::string out = "[";
      for (size_t i = 0; i < j.arr.size(); ++i) {
        if (i) out += ",";
        out += jsonSerialize(j.arr[i]);
      }
      return out + "]";
    }
    case Json::Type::Object: {
      std::string out = "{";
      for (size_t i = 0; i < j.obj.size(); ++i) {
        if (i) out += ",";
        out += "\"" + jsonEscape(j.obj[i].first) + "\":" + jsonSerialize(j.obj[i].second);
      }
      return out + "}";
    }
  }
  return "null";
}

struct JsonParser {
  const char* p;
  const char* end;
  std::string error;
  explicit JsonParser(const std::string& s) : p(s.data()), end(s.data() + s.size()) {}
  void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
  bool consume(char c) { ws(); if (p < end && *p == c) { ++p; return true; } return false; }
  bool parseValue(Json& out, int depth = 0) {
    if (depth > 64) { error = "nesting too deep"; return false; }
    ws();
    if (p >= end) { error = "unexpected end"; return false; }
    if (*p == '{') {
      ++p; out = Json::makeObject();
      if (consume('}')) return true;
      while (true) {
        Json key;
        if (!parseValue(key, depth + 1) || !key.isString()) { error = "object key must be string"; return false; }
        if (!consume(':')) { error = "expected ':'"; return false; }
        Json val;
        if (!parseValue(val, depth + 1)) return false;
        out.set(key.str, std::move(val));
        if (consume(',')) continue;
        if (consume('}')) return true;
        error = "expected ',' or '}'"; return false;
      }
    }
    if (*p == '[') {
      ++p; out = Json::makeArray();
      if (consume(']')) return true;
      while (true) {
        Json val;
        if (!parseValue(val, depth + 1)) return false;
        out.arr.push_back(std::move(val));
        if (consume(',')) continue;
        if (consume(']')) return true;
        error = "expected ',' or ']'"; return false;
      }
    }
    if (*p == '"') {
      ++p; std::string s;
      while (p < end && *p != '"') {
        unsigned char c = static_cast<unsigned char>(*p++);
        if (c == '\\') {
          if (p >= end) { error = "bad escape"; return false; }
          char e = *p++;
          switch (e) {
            case '"': s += '"'; break;
            case '\\': s += '\\'; break;
            case '/': s += '/'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'u': {
              if (end - p < 4) { error = "bad \\u escape"; return false; }
              unsigned cp = 0;
              for (int i = 0; i < 4; ++i) {
                char h = *p++; cp <<= 4;
                if (h >= '0' && h <= '9') cp += h - '0';
                else if (h >= 'a' && h <= 'f') cp += h - 'a' + 10;
                else if (h >= 'A' && h <= 'F') cp += h - 'A' + 10;
                else { error = "bad hex"; return false; }
              }
              // Surrogate pair handling.
              if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                const char* save = p; p += 2; unsigned lo = 0; bool ok = true;
                for (int i = 0; i < 4; ++i) {
                  char h = *p++; lo <<= 4;
                  if (h >= '0' && h <= '9') lo += h - '0';
                  else if (h >= 'a' && h <= 'f') lo += h - 'a' + 10;
                  else if (h >= 'A' && h <= 'F') lo += h - 'A' + 10;
                  else ok = false;
                }
                if (ok && lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                else p = save;
              }
              if (cp < 0x80) s += static_cast<char>(cp);
              else if (cp < 0x800) { s += static_cast<char>(0xC0 | (cp >> 6)); s += static_cast<char>(0x80 | (cp & 63)); }
              else if (cp < 0x10000) { s += static_cast<char>(0xE0 | (cp >> 12)); s += static_cast<char>(0x80 | ((cp >> 6) & 63)); s += static_cast<char>(0x80 | (cp & 63)); }
              else { s += static_cast<char>(0xF0 | (cp >> 18)); s += static_cast<char>(0x80 | ((cp >> 12) & 63)); s += static_cast<char>(0x80 | ((cp >> 6) & 63)); s += static_cast<char>(0x80 | (cp & 63)); }
              break;
            }
            default: error = "bad escape"; return false;
          }
        } else s += static_cast<char>(c);
      }
      if (p >= end) { error = "unterminated string"; return false; }
      ++p; out = Json::makeString(std::move(s)); return true;
    }
    if (end - p >= 4 && std::string(p, p + 4) == "true") { p += 4; out = Json::makeBool(true); return true; }
    if (end - p >= 5 && std::string(p, p + 5) == "false") { p += 5; out = Json::makeBool(false); return true; }
    if (end - p >= 4 && std::string(p, p + 4) == "null") { p += 4; out = Json::null(); return true; }
    const char* start = p;
    if (p < end && *p == '-') ++p;
    bool any = false;
    while (p < end && (std::isdigit(static_cast<unsigned char>(*p)) || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) { ++p; any = true; }
    if (!any) { error = "unexpected character"; return false; }
    try { out = Json::makeNumber(std::stod(std::string(start, p))); }
    catch (...) { error = "bad number"; return false; }
    return true;
  }
  bool parse(Json& out) {
    if (!parseValue(out)) return false;
    ws();
    if (p != end) { error = "trailing data"; return false; }
    return true;
  }
};

inline bool jsonParse(const std::string& s, Json& out, std::string* error = nullptr) {
  JsonParser parser(s);
  bool ok = parser.parse(out);
  if (!ok && error) *error = parser.error;
  return ok;
}

}  // namespace wingman
