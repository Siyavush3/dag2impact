// SPDX-License-Identifier: MIT
#include "textutil.hpp"

#include <cctype>

#include "util.hpp"

namespace imp {

namespace {

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool globAt(const char* p, const char* t) {
    // Iterative glob with backtracking on the last '*'.
    const char* star = nullptr;
    const char* mark = nullptr;
    while (*t) {
        if (*p == '?' || (*p && *p != '*' && lower(*p) == lower(*t))) {
            ++p;
            ++t;
        } else if (*p == '*') {
            star = p++;
            mark = t;
        } else if (star) {
            p = star + 1;
            t = ++mark;
        } else {
            return false;
        }
    }
    while (*p == '*') ++p;
    return *p == 0;
}

bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || (c & 0x80); }

std::string firstWords(const std::string& norm) {
    std::vector<std::string> words;
    std::string w;
    for (char c : norm) {
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            w += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else {
            if (!w.empty()) words.push_back(w);
            w.clear();
            if (words.size() >= 4 || (!words.empty() && c != ' ')) break;
        }
    }
    if (!w.empty() && words.size() < 4) words.push_back(w);
    // CREATE OR REPLACE TABLE / CREATE TEMPORARY TABLE ... -> CREATE TABLE
    std::vector<std::string> keep;
    for (const auto& x : words) {
        if (x == "OR" || x == "REPLACE" || x == "TEMPORARY" || x == "TEMP" || x == "UNLOGGED" || x == "EXTERNAL" ||
            x == "GLOBAL" || x == "LOCAL" || x == "MATERIALIZED" || x == "IF" || x == "NOT" || x == "EXISTS" ||
            x == "UNIQUE" || x == "WRITABLE" || x == "READABLE")
            continue;
        keep.push_back(x);
        if (keep.size() == 2) break;
    }
    return d2d::join(keep, " ");
}

}  // namespace

bool globMatch(const std::string& pattern, const std::string& text) { return globAt(pattern.c_str(), text.c_str()); }

bool matchesAny(const std::string& text, const std::vector<std::string>& patterns) {
    for (const auto& p : patterns) {
        if (p.empty()) continue;
        if (p.find_first_of("*?") != std::string::npos) {
            if (globMatch(p, text)) return true;
        } else if (d2d::icontains(text, p)) {
            return true;
        }
    }
    return false;
}

bool pathPatternMatch(const std::string& pattern0, const std::string& path) {
    std::string pat = d2d::trim(pattern0);
    if (pat.empty() || pat[0] == '#') return false;
    bool anchored = pat[0] == '/' || pat.find('/') < pat.size() - 1;
    if (pat[0] == '/') pat = pat.substr(1);
    bool dirOnly = !pat.empty() && pat.back() == '/';
    if (dirOnly) pat += "**";
    std::string g = d2d::replaceAll(pat, "**", "*");
    if (anchored) {
        // "docs/*" also matches "docs/a/b" in CODEOWNERS only for **; keep it simple: * crosses folders.
        return globMatch(g, path) || globMatch(g + "/*", path);
    }
    // Not anchored: matches the name at any depth.
    std::string name = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
    if (globMatch(g, name)) return true;
    size_t pos = 0;
    while (true) {
        std::string tail = path.substr(pos);
        if (globMatch(g, tail) || globMatch(g + "/*", tail)) return true;
        size_t slash = path.find('/', pos);
        if (slash == std::string::npos) return false;
        pos = slash + 1;
    }
}

std::vector<SqlPiece> splitSql(const std::string& s) {
    std::vector<SqlPiece> out;
    SqlPiece cur;
    int line = 1;
    bool started = false;
    bool space = false;
    size_t startOffset = 0;
    auto put = [&](char c) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            space = true;
            return;
        }
        if (space && started && !cur.text.empty()) {
            cur.text += ' ';
            cur.clean += ' ';
        }
        space = false;
        if (!started) {
            started = true;
            cur.line = line;
            cur.offset = startOffset;
        }
        cur.text += lower(c);
        cur.clean += c;
    };
    auto raw = [&](char c, bool keepCase) {
        cur.text += keepCase ? c : lower(c);
        cur.clean += c;
    };
    auto finish = [&](size_t end) {
        if (started) {
            cur.first = firstWords(cur.text);
            cur.raw = s.substr(cur.offset, end - cur.offset);
            out.push_back(cur);
        }
        cur = SqlPiece();
        started = false;
        space = false;
    };
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        char c = s[i];
        if (!started && !std::isspace(static_cast<unsigned char>(c))) startOffset = i;
        if (c == '\n') ++line;
        if (c == '-' && i + 1 < n && s[i + 1] == '-') {
            while (i < n && s[i] != '\n') ++i;
            space = true;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) {
                if (s[i] == '\n') ++line;
                ++i;
            }
            i += 2;
            space = true;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            put(c);
            ++i;
            while (i < n) {
                if (s[i] == '\n') ++line;
                if (s[i] == '\\' && c == '\'' && i + 1 < n) {
                    raw(s[i], true);
                    raw(s[i + 1], true);
                    i += 2;
                    continue;
                }
                raw(s[i], c == '\'');
                if (s[i] == c) {
                    if (i + 1 < n && s[i + 1] == c) {
                        raw(s[i + 1], true);
                        i += 2;
                        continue;
                    }
                    ++i;
                    break;
                }
                ++i;
            }
            continue;
        }
        if (c == '$') {
            size_t j = i + 1;
            while (j < n && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
            if (j < n && s[j] == '$') {
                std::string tag = s.substr(i, j - i + 1);
                size_t end = s.find(tag, j + 1);
                if (end != std::string::npos) {
                    for (size_t k = i; k < end + tag.size(); ++k) {
                        if (s[k] == '\n') ++line;
                    }
                    put('$');
                    for (size_t k = i + 1; k < end + tag.size(); ++k) raw(s[k], true);
                    i = end + tag.size();
                    continue;
                }
            }
        }
        if (c == ';') {
            finish(i);
            ++i;
            continue;
        }
        put(c);
        ++i;
    }
    finish(n);
    return out;
}

bool isSchemaStatement(const SqlPiece& p) {
    const std::string& f = p.first;
    if (f == "CREATE TABLE") {
        // CREATE TABLE ... AS SELECT writes data.
        return p.text.find(" as select") == std::string::npos && p.text.find(" as with") == std::string::npos &&
               p.text.find(" as (select") == std::string::npos && p.text.find(") as select") == std::string::npos;
    }
    return f == "ALTER TABLE" || f == "DROP TABLE" || f == "CREATE INDEX" || f == "DROP INDEX" || f == "COMMENT ON" ||
           f == "RENAME TABLE" || f == "CREATE SCHEMA" || f == "CREATE DATABASE" || f == "DROP SCHEMA" ||
           f == "DROP DATABASE" || f == "SET" || f == "USE" || f == "GRANT" || f == "REVOKE";
}

std::string logicFingerprint(const std::string& text) {
    std::string r;
    for (const auto& p : splitSql(text)) {
        if (isSchemaStatement(p)) continue;
        r += p.text;
        r += ";\n";
    }
    return r;
}

std::vector<int> findWord(const std::string& text, const std::string& word, size_t maxHits) {
    std::vector<int> lines;
    if (word.empty()) return lines;
    std::string lt = d2d::toLower(text), lw = d2d::toLower(word);
    size_t pos = 0;
    while ((pos = lt.find(lw, pos)) != std::string::npos) {
        bool left = pos == 0 || !identChar(lt[pos - 1]);
        bool right = pos + lw.size() >= lt.size() || !identChar(lt[pos + lw.size()]);
        if (left && right) {
            int line = 1;
            for (size_t k = 0; k < pos; ++k) line += text[k] == '\n';
            if (lines.empty() || lines.back() != line) lines.push_back(line);
            if (lines.size() >= maxHits) break;
        }
        pos += lw.size();
    }
    return lines;
}

std::string lineAt(const std::string& text, int line) {
    size_t pos = 0;
    for (int i = 1; i < line && pos != std::string::npos; ++i) {
        pos = text.find('\n', pos);
        if (pos != std::string::npos) ++pos;
    }
    if (pos == std::string::npos || pos >= text.size()) return {};
    size_t end = text.find('\n', pos);
    return d2d::trim(text.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
}

}  // namespace imp
