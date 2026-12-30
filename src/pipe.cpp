#include "pipe.hpp"

#include <charconv>
#include <stdexcept>
#include <string_view>

namespace patina {
namespace {
using View = std::string_view;

bool selector(View key) {
    return key == "part" || key == "group" || key == "material" || key == "path" || key == "surface" ||
           key == "emissive" || key == "fastener";
}

struct Slot {
    std::string stack;
    size_t index{};
};

// A single pass over bounded input. Only quoted strings and individual numbers
// use the JSON parser. Arrays are flat and no expression evaluation is involved.
struct Pipe {
    Json &recipe;
    View src;
    size_t pos = 0;

    [[noreturn]] void fail(const std::string &why, size_t at = View::npos) const {
        auto prefix = src.substr(0, at == View::npos ? pos : at);
        auto line = 1 + std::count(prefix.begin(), prefix.end(), '\n');
        auto lineStart = prefix.rfind('\n');
        auto column = lineStart == View::npos ? prefix.size() + 1 : prefix.size() - lineStart;
        throw std::invalid_argument("Patina line " + std::to_string(line) + ", column " +
                                    std::to_string(column) + ": " + why);
    }
    char peek() const { return pos < src.size() ? src[pos] : '\0'; }
    bool end() const { return !peek() || peek() == ';' || peek() == '\n'; }
    void spaces() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\r')
            ++pos;
    }
    void separator() {
        size_t before = pos;
        spaces();
        if (!end() && pos == before)
            fail("expected whitespace between arguments");
    }
    bool take(char c) {
        if (peek() != c)
            return false;
        ++pos;
        return true;
    }
    std::string word(const char *expected) {
        size_t start = pos;
        while (!end() && View(" \t\r=[]{}|,\"").find(peek()) == View::npos)
            ++pos;
        if (start == pos)
            fail(std::string("expected ") + expected);
        return std::string(src.substr(start, pos - start));
    }
    std::string quoted() {
        size_t start = pos++;
        while (peek() && peek() != '\n') {
            if (take('"')) {
                auto value = Json::parse(src.substr(start, pos - start), nullptr, false);
                if (!value.is_string())
                    fail("invalid JSON string or escape", start);
                return value.get<std::string>();
            }
            if (take('\\') && (!peek() || peek() == '\n'))
                break;
            ++pos;
        }
        fail("unterminated double-quoted string", start);
    }
    Json number(std::string token, size_t at) {
        if (token.starts_with('.') || token.starts_with("-."))
            token.insert(token.find('.'), "0");
        auto n = Json::parse(token, nullptr, false);
        if (!n.is_number())
            fail("expected a finite JSON number", at);
        return n;
    }
    Json value(View key) {
        if (peek() == '"')
            return quoted();
        if (take('[')) {
            Json values = Json::array();
            spaces();
            if (!take(']')) {
                for (;;) {
                    size_t start = pos;
                    values.push_back(number(word("number in array"), start));
                    spaces();
                    if (take(']'))
                        break;
                    if (!take(','))
                        fail("expected ',' or ']' in numeric array");
                    spaces();
                }
            }
            return values;
        }
        size_t start = pos;
        auto token = word("a value or double-quoted string");
        if (token == "null")
            return nullptr;
        // Numeric-looking hull numbers and selector globs must keep leading zeroes.
        auto filter = key.starts_with("near_") ? key.substr(5) : key;
        if (key == "a" || key == "b" || key == "use_mask" || key == "text" || key == "image" ||
            key == "name" || (selector(filter) && filter != "emissive" && filter != "fastener"))
            return token;
        if (token == "true" || token == "false")
            return token == "true";
        // A minus also starts direction names such as -z.
        auto digits = View(token).substr(token.front() == '-' ? 1 : 0);
        if (!digits.empty() && View(".0123456789").find(digits.front()) != View::npos)
            return number(token, start);
        return token;
    }
    Json fields() {
        Json args = Json::object();
        while (!end()) {
            size_t start = pos;
            auto key = word("key=value");
            if (args.contains(key))
                fail("duplicate field '" + key + "'", start);
            spaces();
            if (!take('='))
                fail("expected '=' after '" + key + "'");
            spaces();
            args[key] = value(key);
            separator();
        }
        if (args.empty())
            fail("expected at least one key=value");
        return args;
    }

    size_t index(View digits, size_t at) {
        size_t result{};
        auto [p, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), result);
        if (ec != std::errc() || p != digits.data() + digits.size())
            fail("expected a zero-based integer index", at);
        return result;
    }
    Slot named(const std::string &name, size_t at) {
        Slot found;
        for (auto stack : {"layers", "decals", "masks"}) {
            if (!recipe.contains(stack))
                continue;
            auto &items = recipe.at(stack);
            for (size_t i = 0; i < items.size(); ++i) {
                if (!items[i].contains("name") || items[i].at("name") != name)
                    continue;
                if (!found.stack.empty())
                    fail("ambiguous name '" + name + "', use @layer:N or @decal:N", at);
                found = {stack, i};
            }
        }
        return found;
    }
    Slot address(View target, size_t at) {
        if (!target.starts_with("@layer:") && !target.starts_with("@decal:"))
            fail("expected @layer:N or @decal:N", at);
        Slot where{target.starts_with("@layer:") ? "layers" : "decals", index(target.substr(7), at + 7)};
        if (!recipe.contains(where.stack) || where.index >= recipe.at(where.stack).size())
            fail("no entry at " + std::string(target), at);
        return where;
    }
    void patch(Json &item, const Json &args, size_t at, bool fresh) {
        if (args.contains("select"))
            fail("use flat selectors such as part=skin or all=true", at);
        if (args.contains("all")) {
            if (args.at("all") != true)
                fail("only all=true selects everything", at);
            item["select"] = Json::object();
        }
        bool filtered = false;
        for (auto &[key, v] : args.items()) {
            if (key == "all")
                continue;
            bool filter = selector(key);
            filtered |= filter;
            Json &dest = filter ? item["select"] : item;
            if (v.is_null())
                dest.erase(key);
            else
                dest[key] = v;
        }
        if (filtered && args.contains("all"))
            fail("all=true cannot be combined with other selectors", at);
        if ((fresh || filtered) && !args.contains("all") && item.at("select").empty())
            fail("give a selector such as part=skin or use all=true explicitly", at);
    }
    void statement() {
        size_t at = pos;
        auto cmd = word("a command");
        separator();
        if (cmd == "clear") {
            recipe = Json::object();
            return;
        }
        if (cmd == "settings") {
            auto args = fields();
            if (args.contains("masks") || args.contains("layers") || args.contains("decals"))
                fail("settings cannot replace layer or decal stacks", at);
            recipe.merge_patch(args);
            return;
        }
        bool fresh = cmd == "mask" || cmd == "paint" || cmd == "decal";
        if (!fresh && cmd != "set" && cmd != "remove" && cmd != "move")
            fail("expected settings, mask, paint, decal, set, move, remove or clear", at);
        size_t start = pos;
        bool byIndex = peek() == '@';
        auto target = peek() == '"' ? quoted() : word("a name or stack address");
        separator();
        if (fresh && byIndex)
            fail("mask, paint and decal require a name, use set to edit by index", start);
        Slot slot = byIndex ? address(target, start) : named(target, start);
        if (!fresh && slot.stack.empty())
            fail("unknown name '" + target + "'", start);
        if (fresh) {
            std::string stack = cmd == "paint" ? "layers" : cmd == "mask" ? "masks" : "decals";
            if (!slot.stack.empty() && slot.stack != stack)
                fail("'" + target + "' already belongs to the other stack", start);
            auto args = fields();
            if (args.contains("name"))
                fail("give the name immediately after " + cmd, start);
            Json entry{{"name", target}, {"select", Json::object()}};
            if (cmd == "mask")
                entry.erase("select");
            patch(entry, args, start, cmd != "mask");
            if (slot.stack.empty())
                recipe[stack].push_back(std::move(entry));
            else
                recipe.at(stack)[slot.index] = std::move(entry);
            return;
        }
        auto &items = recipe.at(slot.stack);
        if (cmd == "set") {
            patch(items.at(slot.index), fields(), start, false);
            return;
        }
        size_t dest = 0;
        if (cmd == "move") {
            size_t i = pos;
            dest = index(word("destination index"), i);
            if (dest >= items.size())
                fail("destination outside " + slot.stack + " stack", i);
            spaces();
        }
        Json entry = std::move(items.at(slot.index));
        items.erase(slot.index);
        if (cmd == "move")
            items.insert(items.begin() + dest, std::move(entry));
    }
    void run() {
        if (src.size() > 65536)
            fail("input exceeds 65536 bytes");
        if (auto nul = src.find('\0'); nul != View::npos)
            fail("unexpected NUL byte", nul);
        size_t count = 0;
        while (peek()) {
            spaces();
            if (!end()) {
                if (++count > 512)
                    fail("input exceeds 512 statements");
                statement();
                if (!end())
                    fail("unexpected argument, separate commands with ';' or a newline");
            }
            if (peek())
                ++pos;
        }
        if (!count)
            fail("expected at least one statement");
    }
};
} // namespace

void applyCode(Json &recipe, const std::string &code) {
    Pipe{recipe, code}.run();
}
} // namespace patina
