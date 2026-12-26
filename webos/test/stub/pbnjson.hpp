// A small strict JSON reader and writer with the part of the pbnjson C++ API
// that the plugin uses. As in pbnjson a JValue refers to a value: a copy of it
// is the same value, duplicate() makes a new one, a missing key and a text that
// is not JSON give an invalid value, which is also null, and put() replaces.
#pragma once

#include <sys/types.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace pbnjson {

struct Node;
using NodeRef = std::shared_ptr<Node>;

struct Node {
  // 0 null, b bool, n number, s string, a array, o object, i invalid
  char type = '0';
  bool flag = false;
  std::string text;  // of a string, or of a number as it was written
  std::vector<NodeRef> items;
  std::vector<std::pair<std::string, NodeRef>> members;

  // Replaces the value of a key that is there, as in a map.
  void set(const std::string& key, const NodeRef& value) {
    for (auto& m : members) {
      if (m.first == key) {
        m.second = value;
        return;
      }
    }
    members.push_back({key, value});
  }
};

class JValue {
 public:
  JValue() : JValue('0') {}
  JValue(const NodeRef& n) : node(n) {}
  JValue(bool value) : JValue('b') { node->flag = value; }
  JValue(int32_t value) : JValue('n') { node->text = std::to_string(value); }
  JValue(int64_t value) : JValue('n') { node->text = std::to_string(value); }
  JValue(const char* value) : JValue('s') { node->text = value; }
  JValue(const std::string& value) : JValue('s') { node->text = value; }

  static JValue ofType(char type) { return JValue(type); }

  bool isValid() const { return node->type != 'i'; }
  bool isNull() const { return node->type == '0' || node->type == 'i'; }
  bool isObject() const { return node->type == 'o'; }
  bool isArray() const { return node->type == 'a'; }
  bool isNumber() const { return node->type == 'n'; }
  bool isString() const { return node->type == 's'; }
  bool isBoolean() const { return node->type == 'b'; }

  JValue operator[](const char* key) const {
    for (const auto& m : node->members) {
      if (m.first == key) return JValue(m.second);
    }
    return JValue('i');
  }
  JValue operator[](const std::string& key) const {
    return (*this)[key.c_str()];
  }
  template <class I, class = std::enable_if_t<std::is_integral<I>::value>>
  JValue operator[](I i) const {
    return JValue(node->items.at(i));
  }
  bool put(const std::string& key, const JValue& value) {
    if (!isObject()) return false;
    node->set(key, value.node);
    return true;
  }
  JValue duplicate() const { return JValue(copy(node)); }

  ssize_t arraySize() const { return isArray() ? node->items.size() : -1; }
  ssize_t objectSize() const { return isObject() ? node->members.size() : -1; }
  std::string asString() const { return isString() ? node->text : ""; }
  bool asBool() const { return node->flag; }
  template <class T>
  void asNumber(T& value) const {
    value = static_cast<T>(std::strtod(node->text.c_str(), nullptr));
  }
  template <class T>
  T asNumber() const {
    T value;
    asNumber(value);
    return value;
  }
  std::vector<std::pair<JValue, JValue>> children() const {
    std::vector<std::pair<JValue, JValue>> result;
    for (const auto& m : node->members) {
      result.push_back({JValue(m.first), JValue(m.second)});
    }
    return result;
  }

  NodeRef node;

 private:
  explicit JValue(char type) : node(std::make_shared<Node>()) {
    node->type = type;
  }
  static NodeRef copy(const NodeRef& from) {
    NodeRef to = std::make_shared<Node>(*from);
    for (NodeRef& item : to->items) item = copy(item);
    for (auto& m : to->members) m.second = copy(m.second);
    return to;
  }
};

inline JValue Object() { return JValue::ofType('o'); }

// Takes JSON only: no trailing comma, no text after the value.
struct Reader {
  const std::string& text;
  size_t at = 0;
  bool ok = true;
  // Whether an object had a key twice. The last one counts.
  bool duplicate_key = false;

  explicit Reader(const std::string& t) : text(t) {}

  NodeRef document() {
    NodeRef node = value(0);
    space();
    if (at != text.size()) ok = false;
    return node;
  }

 private:
  char peek() const { return at < text.size() ? text[at] : '\0'; }
  void space() {
    while (at < text.size() && std::strchr(" \t\r\n", text[at]) && text[at]) {
      at++;
    }
  }
  bool take(char c) {
    space();
    if (peek() != c) return false;
    at++;
    return true;
  }
  void need(char c) {
    if (!take(c)) ok = false;
  }
  bool word(const char* w) {
    if (text.compare(at, std::strlen(w), w) != 0) return false;
    at += std::strlen(w);
    return true;
  }
  void digits() {
    if (!isdigit(static_cast<unsigned char>(peek()))) ok = false;
    while (isdigit(static_cast<unsigned char>(peek()))) at++;
  }
  std::string number() {
    const size_t start = at;
    if (peek() == '-') at++;
    if (peek() == '0') {
      at++;
    } else {
      digits();
    }
    if (peek() == '.') {
      at++;
      digits();
    }
    if (peek() == 'e' || peek() == 'E') {
      at++;
      if (peek() == '+' || peek() == '-') at++;
      digits();
    }
    return text.substr(start, at - start);
  }
  std::string string() {
    std::string out;
    need('"');
    while (ok && peek() != '"') {
      if (at >= text.size() || static_cast<unsigned char>(peek()) < 0x20) {
        ok = false;
        break;
      }
      char c = text[at++];
      if (c == '\\') {
        c = peek();
        at++;
        const char* found = c ? std::strchr("\"\\/bfnrtu", c) : nullptr;
        if (!found) {
          ok = false;
        } else if (c == 'u') {
          const std::string code = text.substr(at, 4);
          if (code.size() != 4 ||
              code.find_first_not_of("0123456789abcdefABCDEF") !=
                  std::string::npos) {
            ok = false;
          } else {
            out += static_cast<char>(std::strtol(code.c_str(), nullptr, 16));
            at += 4;
          }
          continue;
        } else {
          c = "\"\\/\b\f\n\r\t"[found - "\"\\/bfnrtu"];
        }
      }
      out += c;
    }
    need('"');
    return out;
  }
  NodeRef value(int depth) {
    NodeRef node = std::make_shared<Node>();
    space();
    if (depth > 200) {
      ok = false;
    } else if (take('{')) {
      node->type = 'o';
      if (take('}')) return node;
      do {
        space();
        const std::string key = string();
        need(':');
        const size_t before = node->members.size();
        node->set(key, value(depth + 1));
        if (node->members.size() == before) duplicate_key = true;
      } while (ok && take(','));
      need('}');
    } else if (take('[')) {
      node->type = 'a';
      if (take(']')) return node;
      do {
        node->items.push_back(value(depth + 1));
      } while (ok && take(','));
      need(']');
    } else if (peek() == '"') {
      node->type = 's';
      node->text = string();
    } else if (word("true")) {
      node->type = 'b';
      node->flag = true;
    } else if (word("false")) {
      node->type = 'b';
    } else if (!word("null")) {
      node->type = 'n';
      node->text = number();
    }
    return node;
  }
};

struct JDomParser {
  static JValue fromString(const std::string& text) {
    Reader reader(text);
    const NodeRef node = reader.document();
    return reader.ok ? JValue(node) : JValue::ofType('i');
  }
  // The plugin reads only appinfo.json.
  static JValue fromFile(const char*) {
    return fromString("{\"enablePigScreenSaver\":false}");
  }
};

struct JSchema {
  static JSchema AllSchema() { return {}; }
};

struct JGenerator {
  explicit JGenerator(void*) {}

  // As the real one it stops at a depth of about 127, and still returns true.
  bool toString(const JValue& value, JSchema, std::string& out) {
    if (!value.isValid()) return false;
    bool whole = true;
    write(*value.node, out, 1, whole);
    return true;
  }

 private:
  static void quote(const std::string& text, std::string& out) {
    out += '"';
    for (char c : text) {
      if (static_cast<unsigned char>(c) < 0x20) {
        char code[8];
        snprintf(code, sizeof(code), "\\u%04x", c);
        out += code;
        continue;
      }
      if (c == '"' || c == '\\') out += '\\';
      out += c;
    }
    out += '"';
  }
  static void write(const Node& node, std::string& out, int depth,
                    bool& whole) {
    const char* comma = "";
    if (depth > 127) whole = false;
    if (!whole) return;
    switch (node.type) {
      case 'o':
        out += '{';
        for (const auto& m : node.members) {
          out += comma;
          quote(m.first, out);
          out += ':';
          write(*m.second, out, depth + 1, whole);
          if (!whole) return;
          comma = ",";
        }
        out += '}';
        break;
      case 'a':
        out += '[';
        for (const NodeRef& item : node.items) {
          out += comma;
          write(*item, out, depth + 1, whole);
          if (!whole) return;
          comma = ",";
        }
        out += ']';
        break;
      case 's':
        quote(node.text, out);
        break;
      case 'n':
        out += node.text;
        break;
      case 'b':
        out += node.flag ? "true" : "false";
        break;
      default:
        out += "null";
    }
  }
};

}  // namespace pbnjson
