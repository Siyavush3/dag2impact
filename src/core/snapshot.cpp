// SPDX-License-Identifier: MIT
#include "snapshot.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#ifndef _WIN32
#include <sys/wait.h>
#endif

#include "textutil.hpp"
#include "util.hpp"

namespace fs = std::filesystem;

namespace imp {

using d2d::pathFromUtf8;
using d2d::pathToUtf8;
using d2d::toLower;

namespace {

const uintmax_t kMaxFile = 20u * 1024u * 1024u;

const std::set<std::string>& skippedDirs() {
    static const std::set<std::string> s = {".git", ".hg", ".svn", "venv", ".venv", "env", "node_modules", "__pycache__",
                                            ".tox", "dbt_packages", "target", ".idea", ".vscode", "site-packages",
                                            ".mypy_cache", ".pytest_cache", "logs", "dbt_modules", ".eggs", "build",
                                            "dist", "impact"};
    return s;
}

bool wanted(const std::string& path, const std::vector<std::string>& excludes) {
    if (!isSqlPath(path) && !isPythonPath(path) && !isOwnersPath(path)) return false;
    return !matchesAny(path, excludes);
}

void addFile(Snapshot& out, const std::string& path, const std::string& absPath, std::string text) {
    if (isOwnersPath(path)) {
        out.ownerPaths.push_back(path);
        out.ownerFiles.push_back(std::move(text));
        return;
    }
    d2d::SourceFile f;
    f.path = path;
    f.absPath = absPath;
    f.isSql = isSqlPath(path);
    f.text = std::move(text);
    out.files.push_back(std::move(f));
}

void sortFiles(Snapshot& s) {
    std::sort(s.files.begin(), s.files.end(),
              [](const d2d::SourceFile& a, const d2d::SourceFile& b) { return a.path < b.path; });
}

std::string firstLine(const std::string& s) {
    size_t e = s.find_first_of("\r\n");
    return d2d::trim(e == std::string::npos ? s : s.substr(0, e));
}

std::string git(const std::string& repo) { return "git -C " + shellQuote(repo) + " "; }

// A revision or a range is a name for git, never an option or shell text.
bool safeRevision(const std::string& rev) {
    if (rev.empty() || rev[0] == '-') return false;
    for (char ch : rev) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (!(std::isalnum(u) || u >= 0x80 || std::string("._/@{}~^+-:").find(ch) != std::string::npos)) return false;
    }
    return true;
}

bool skippedPath(const std::string& path) {
    auto parts = d2d::split(path, '/');
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        if (skippedDirs().count(toLower(parts[i]))) return true;
    }
    return false;
}

// Reads blobs (id, path) with one git cat-file call and adds them to `out` under `virtualRoot`.
bool readBlobs(const std::string& top, const std::vector<std::pair<std::string, std::string>>& blobs, const std::string& tag,
               const fs::path& virtualRoot, Snapshot& out, std::string& error) {
    if (blobs.empty()) return true;
    std::error_code ec;
    fs::path list = fs::temp_directory_path(ec) / ("dag2impact-" + tag + "-" +
                                                    std::to_string(reinterpret_cast<uintptr_t>(&out) % 100000) + ".txt");
    {
        std::ofstream f(list, std::ios::binary);
        for (const auto& b : blobs) f << b.first << "\n";
        if (!f) {
            error = "cannot write a temporary file";
            return false;
        }
    }
    std::string data;
    int rc = 0;
    bool ok = runCommand(git(top) + "cat-file --batch < " + shellQuote(pathToUtf8(list)), data, rc);
    fs::remove(list, ec);
    if (!ok || rc != 0) {
        error = "git cat-file failed";
        return false;
    }
    size_t pos = 0;
    for (const auto& b : blobs) {
        size_t nl = data.find('\n', pos);
        if (nl == std::string::npos) break;
        auto head = d2d::split(data.substr(pos, nl - pos), ' ');
        pos = nl + 1;
        if (head.size() < 3 || head[1] != "blob") continue;  // "<id> missing"
        size_t size = static_cast<size_t>(std::stoull(head[2]));
        if (pos + size > data.size()) break;
        std::string text = data.substr(pos, size);
        pos += size + 1;
        if (size > kMaxFile) continue;
        addFile(out, b.second, pathToUtf8(virtualRoot / pathFromUtf8(b.second)), std::move(text));
    }
    return true;
}

}  // namespace

const d2d::SourceFile* Snapshot::find(const std::string& path) const {
    auto it = std::lower_bound(files.begin(), files.end(), path,
                               [](const d2d::SourceFile& f, const std::string& p) { return f.path < p; });
    if (it != files.end() && it->path == path) return &*it;
    for (const auto& f : files) {
        if (f.path == path) return &f;
    }
    return nullptr;
}

bool isSqlPath(const std::string& path) {
    static const std::set<std::string> s = {".sql", ".hql", ".ddl", ".dml", ".psql", ".pgsql", ".tsql", ".bql"};
    size_t dot = path.rfind('.');
    if (dot == std::string::npos || path.find('/', dot) != std::string::npos) return false;
    return s.count(toLower(path.substr(dot))) != 0;
}

bool isPythonPath(const std::string& path) { return d2d::endsWith(toLower(path), ".py"); }

bool isOwnersPath(const std::string& path) {
    std::string p = toLower(path);
    return p == "owners.yml" || p == "owners.yaml" || p == ".dag2impact/owners.yml" || p == "codeowners" ||
           p == ".github/codeowners" || p == "docs/codeowners" || p == ".gitlab/codeowners";
}

std::string shellQuote(const std::string& arg) {
#ifdef _WIN32
    std::string r = "\"";
    for (char c : arg) {
        if (c == '"') r += "\\\"";
        else r += c;
    }
    // A trailing backslash would escape the closing quote.
    if (!arg.empty() && arg.back() == '\\') r += '\\';
    return r + "\"";
#else
    std::string r = "'";
    for (char c : arg) {
        if (c == '\'') r += "'\\''";
        else r += c;
    }
    return r + "'";
#endif
}

bool runCommand(const std::string& command, std::string& output, int& exitCode) {
    output.clear();
    exitCode = -1;
#ifdef _WIN32
    // cmd.exe removes the first and the last quote of a command that starts with one.
    std::wstring cmd = pathFromUtf8("\"" + command + " 2>nul\"").wstring();
    FILE* p = _wpopen(cmd.c_str(), L"rb");
#else
    FILE* p = popen((command + " 2>/dev/null").c_str(), "r");
#endif
    if (!p) return false;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, p)) > 0) output.append(buf, n);
#ifdef _WIN32
    exitCode = _pclose(p);
#else
    int st = pclose(p);
    exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
    return true;
}

bool loadFolder(const std::string& dir, const std::vector<std::string>& excludes, Snapshot& out, std::string& error) {
    std::error_code ec;
    fs::path root = pathFromUtf8(dir);
    if (!fs::is_directory(root, ec)) {
        error = "folder not found: " + dir;
        return false;
    }
    root = fs::weakly_canonical(fs::absolute(root, ec), ec);
    out.root = pathToUtf8(root);
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    if (ec) {
        error = "cannot open folder: " + dir;
        return false;
    }
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        const fs::path& p = it->path();
        std::string name = pathToUtf8(p.filename());
        if (it->is_directory(ec)) {
            if (skippedDirs().count(toLower(name)) || (name.size() > 1 && name[0] == '.' && name != ".github" &&
                                                        name != ".gitlab" && name != ".dag2impact")) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        std::string rel = d2d::replaceAll(pathToUtf8(fs::relative(p, root, ec)), "\\", "/");
        if (ec || !wanted(rel, excludes)) continue;
        if (fs::file_size(p, ec) > kMaxFile || ec) continue;
        std::string text;
        if (!d2d::readTextFile(p, text)) continue;
        addFile(out, rel, pathToUtf8(p), std::move(text));
    }
    sortFiles(out);
    return true;
}

bool isGitRepo(const std::string& dir) {
    std::string out;
    int rc = 0;
    return runCommand(git(dir) + "rev-parse --is-inside-work-tree", out, rc) && rc == 0 && firstLine(out) == "true";
}

bool loadGitRevision(const std::string& repo, const std::string& rev0, const std::vector<std::string>& excludes,
                     Snapshot& out, std::string& error) {
    std::string top;
    int rc = 0;
    if (!runCommand(git(repo) + "rev-parse --show-toplevel", top, rc) || rc != 0 || firstLine(top).empty()) {
        error = "not a git repository (or git is not installed): " + repo;
        return false;
    }
    top = firstLine(top);
    std::string rev = d2d::trim(rev0);
    out.rev = rev.empty() ? "WORKTREE" : rev;
    if (rev.empty() || d2d::iequals(rev, "WORKTREE")) {
        if (!loadFolder(top, excludes, out, error)) return false;
        out.root = top;
        return true;
    }
    out.root = top;
    if (!safeRevision(rev)) {
        error = "not a valid revision: " + rev;
        return false;
    }
    std::string commit;
    if (!runCommand(git(top) + "rev-parse --verify --quiet " + shellQuote(rev + "^{commit}"), commit, rc) || rc != 0 ||
        firstLine(commit).empty()) {
        error = "unknown revision: " + rev;
        return false;
    }
    out.commit = firstLine(commit);

    std::string listing;
    if (!runCommand(git(top) + "ls-tree -r -z --full-tree " + out.commit, listing, rc) || rc != 0) {
        error = "git ls-tree failed for " + rev;
        return false;
    }
    std::vector<std::pair<std::string, std::string>> blobs;  // sha, path
    size_t pos = 0;
    while (pos < listing.size()) {
        size_t end = listing.find('\0', pos);
        if (end == std::string::npos) end = listing.size();
        std::string entry = listing.substr(pos, end - pos);
        pos = end + 1;
        size_t tab = entry.find('\t');
        if (tab == std::string::npos) continue;
        auto meta = d2d::split(entry.substr(0, tab), ' ');
        std::string path = entry.substr(tab + 1);
        if (meta.size() < 3 || meta[1] != "blob" || path.find('\n') != std::string::npos) continue;
        if (skippedPath(path) || !wanted(path, excludes)) continue;
        blobs.emplace_back(meta[2], path);
    }
    std::error_code ec;
    fs::path virtualRoot = fs::temp_directory_path(ec) / ("dag2impact-rev-" + out.commit.substr(0, 12));
    if (!readBlobs(top, blobs, out.commit.substr(0, 12), virtualRoot, out, error)) {
        error += " for " + rev;
        return false;
    }
    sortFiles(out);
    return true;
}

GitRefs listGitRefs(const std::string& repo) {
    GitRefs r;
    std::string out;
    int rc = 0;
    if (!runCommand(git(repo) + "for-each-ref " + shellQuote("--format=%(refname)") + " refs/heads refs/remotes refs/tags", out, rc) || rc != 0)
        return r;
    for (const auto& line0 : d2d::split(out, '\n')) {
        std::string line = d2d::trim(line0);
        if (d2d::startsWith(line, "refs/heads/")) r.branches.push_back(line.substr(11));
        else if (d2d::startsWith(line, "refs/remotes/") && !d2d::endsWith(line, "/HEAD"))
            r.branches.push_back(line.substr(13));
        else if (d2d::startsWith(line, "refs/tags/")) r.tags.push_back(line.substr(10));
    }
    std::stable_partition(r.branches.begin(), r.branches.end(),
                          [](const std::string& b) { return b.find('/') == std::string::npos; });
    if (runCommand(git(repo) + "log -30 " + shellQuote("--format=%h%x09%s"), out, rc) && rc == 0) {
        for (const auto& line : d2d::split(out, '\n')) {
            size_t tab = line.find('\t');
            if (tab != std::string::npos) r.commits.emplace_back(line.substr(0, tab), d2d::trim(line.substr(tab + 1)));
        }
    }
    if (runCommand(git(repo) + "rev-parse --abbrev-ref HEAD", out, rc) && rc == 0) r.current = firstLine(out);
    return r;
}

bool listGitCommits(const std::string& repo, const std::string& range, int maxCount, std::vector<GitCommit>& out,
                    std::string& error) {
    out.clear();
    std::string r = d2d::trim(range.empty() ? std::string("HEAD") : range);
    if (!safeRevision(r)) {
        error = "not a valid revision: " + r;
        return false;
    }
    std::string text;
    int rc = 0;
    std::string cmd = git(repo) + "log --first-parent " + shellQuote("--format=%H%x1f%h%x1f%P%x1f%an%x1f%ad%x1f%s%x1e") +
                      " --date=short";
    if (maxCount > 0) cmd += " --max-count=" + std::to_string(maxCount);
    cmd += " " + shellQuote(r) + " --";
    if (!runCommand(cmd, text, rc) || rc != 0) {
        error = "git log failed for " + r + " (not a git repository, or an unknown revision)";
        return false;
    }
    for (const auto& rec : d2d::split(text, '\x1e')) {
        auto f = d2d::split(d2d::trim(rec), '\x1f');
        if (f.size() < 6) continue;
        GitCommit c;
        c.id = d2d::trim(f[0]);
        c.shortId = f[1];
        c.parent = d2d::split(f[2], ' ').empty() ? std::string() : d2d::split(f[2], ' ')[0];
        c.author = f[3];
        c.date = f[4];
        c.subject = f[5];
        out.push_back(c);
    }
    std::reverse(out.begin(), out.end());
    return true;
}

bool advanceGitRevision(const Snapshot& prev, const std::string& to, const std::vector<std::string>& excludes,
                        Snapshot& out, std::vector<std::string>& changedPaths, std::string& error) {
    changedPaths.clear();
    if (!safeRevision(to)) {
        error = "not a valid revision: " + to;
        return false;
    }
    std::string top = prev.root;
    std::string commit;
    int rc = 0;
    if (!runCommand(git(top) + "rev-parse --verify --quiet " + shellQuote(to + "^{commit}"), commit, rc) || rc != 0 ||
        firstLine(commit).empty()) {
        error = "unknown revision: " + to;
        return false;
    }
    commit = firstLine(commit);
    const char* emptyTree = "4b825dc642cb6eb9a060e54bf8d69288fbee4904";
    std::string from = prev.commit.empty() ? std::string(emptyTree) : prev.commit;
    std::string diff;
    if (!runCommand(git(top) + "diff-tree -r -z --no-renames " + from + " " + commit, diff, rc) || rc != 0) {
        error = "git diff-tree failed for " + to;
        return false;
    }
    std::set<std::string> removed;
    std::vector<std::pair<std::string, std::string>> blobs;
    auto tokens = d2d::split(diff, '\0');
    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        const std::string& meta = tokens[i];
        if (meta.empty() || meta[0] != ':') continue;
        const std::string& path = tokens[i + 1];
        ++i;
        auto m = d2d::split(meta.substr(1), ' ');
        if (m.size() < 5 || skippedPath(path) || !wanted(path, excludes)) continue;
        changedPaths.push_back(path);
        removed.insert(path);
        if (m[4] != "D" && m[1] != "160000") blobs.emplace_back(m[3], path);
    }
    std::error_code ec;
    fs::path virtualRoot = fs::temp_directory_path(ec) / ("dag2impact-rev-" + commit.substr(0, 12));
    Snapshot s;
    s.label = prev.label;
    s.root = top;
    s.rev = to;
    s.commit = commit;
    for (const auto& f : prev.files) {
        if (removed.count(f.path)) continue;
        d2d::SourceFile g = f;
        g.absPath = pathToUtf8(virtualRoot / pathFromUtf8(f.path));
        s.files.push_back(std::move(g));
    }
    for (size_t i = 0; i < prev.ownerPaths.size(); ++i) {
        if (removed.count(prev.ownerPaths[i])) continue;
        s.ownerPaths.push_back(prev.ownerPaths[i]);
        s.ownerFiles.push_back(prev.ownerFiles[i]);
    }
    if (!readBlobs(top, blobs, commit.substr(0, 12), virtualRoot, s, error)) {
        error += " for " + to;
        return false;
    }
    sortFiles(s);
    out = std::move(s);
    return true;
}

}  // namespace imp
