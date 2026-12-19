// SPDX-License-Identifier: MIT
// One state of a project: the SQL and Python files of a folder or of a git revision.
#pragma once

#include <string>
#include <vector>

#include "app.hpp"  // d2d::SourceFile

namespace imp {

struct Snapshot {
    std::string label;  // "base" / "head" or the revision as given
    std::string root;   // folder (UTF-8), or the repository for a git revision
    std::string rev;    // git revision, empty for a folder
    std::string commit; // resolved commit id, empty for a folder
    // path: relative to the root, '/' separators. absPath: real path for a folder,
    // a virtual absolute path for a git revision (used to resolve files that DAG code opens).
    std::vector<d2d::SourceFile> files;
    std::vector<std::string> ownerFiles;  // texts of owners.yml / CODEOWNERS found in the root
    std::vector<std::string> ownerPaths;

    const d2d::SourceFile* find(const std::string& path) const;
};

// The files that matter: SQL (.sql, .hql, .ddl ...) and Python. Folders such as
// .git, venv, node_modules and target are skipped. `excludes` are substrings or * ? globs.
bool loadFolder(const std::string& dir, const std::vector<std::string>& excludes, Snapshot& out, std::string& error);

// Reads a revision of a git repository without checking it out (git ls-tree + git cat-file).
// rev "WORKTREE" (or empty) reads the working folder as it is, with uncommitted changes.
bool loadGitRevision(const std::string& repo, const std::string& rev, const std::vector<std::string>& excludes,
                     Snapshot& out, std::string& error);

// Runs a command and returns its standard output. The command is UTF-8.
bool runCommand(const std::string& command, std::string& output, int& exitCode);

// Quotes an argument for the shell of this system.
std::string shellQuote(const std::string& arg);

// Branches, tags and recent commits of a repository, for the app. Empty if git is missing.
struct GitRefs {
    std::vector<std::string> branches;  // local first, then remote (origin/main)
    std::vector<std::string> tags;
    std::vector<std::pair<std::string, std::string>> commits;  // short id, subject
    std::string current;                                       // current branch or commit
};
GitRefs listGitRefs(const std::string& repo);

// A commit of a history, oldest first.
struct GitCommit {
    std::string id, shortId, parent;  // parent: the first parent, empty for the first commit
    std::string author, date, subject;
};
// The commits of a branch, tag or range (main, v1.0..main), first parents only, oldest
// first. maxCount 0: all.
bool listGitCommits(const std::string& repo, const std::string& range, int maxCount, std::vector<GitCommit>& out,
                    std::string& error);
// The state of revision `to` made from a loaded state of an earlier commit: only the files
// that changed are read (git diff-tree). prev.commit empty: the empty repository.
// prev.root must be the repository root. changedPaths: the wanted files that changed.
bool advanceGitRevision(const Snapshot& prev, const std::string& to, const std::vector<std::string>& excludes,
                        Snapshot& out, std::vector<std::string>& changedPaths, std::string& error);

// True if the folder is inside a git work tree.
bool isGitRepo(const std::string& dir);

bool isSqlPath(const std::string& path);
bool isPythonPath(const std::string& path);
bool isOwnersPath(const std::string& path);  // owners.yml, .github/CODEOWNERS ...

}  // namespace imp
