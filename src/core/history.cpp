// SPDX-License-Identifier: MIT
#include "history.hpp"

#include <algorithm>
#include <map>

#include "util.hpp"

namespace imp {

int HistoryResult::count(Level l) const {
    int n = 0;
    for (const auto& s : steps) n += s.analysis.count(l);
    return n;
}

int HistoryResult::stepsWith(Level l) const {
    int n = 0;
    for (const auto& s : steps) n += !s.analysis.changes.empty() && s.analysis.verdict == l;
    return n;
}

std::vector<std::pair<std::string, std::vector<HistoryEvent>>> historyTimeline(const HistoryResult& h) {
    std::map<std::string, std::vector<HistoryEvent>> m;
    for (size_t s = 0; s < h.steps.size(); ++s) {
        const Analysis& a = h.steps[s].analysis;
        for (size_t c = 0; c < a.changes.size(); ++c) {
            const Change& ch = a.changes[c];
            std::string key;
            if (d2d::startsWith(ch.object, "dag:")) key = "DAG " + a.label(ch.object);
            else if (d2d::startsWith(ch.object, "file:")) {
                key = ch.object.substr(5);
                if (!ch.column.empty()) key += ": " + ch.column;
            } else {
                key = a.label(ch.object);
                if (!ch.column.empty()) key += "." + ch.column;
            }
            m[key].push_back({s, c});
        }
    }
    return {m.begin(), m.end()};
}

bool analyzeHistory(const HistoryOptions& opt, HistoryResult& out, std::string& error, const d2d::LogFn& log,
                    const HistoryProgress& progress) {
    auto say = [&](const std::string& s) {
        if (log) log(s);
    };
    out = HistoryResult();
    out.repo = opt.repo;
    out.range = opt.range.empty() ? std::string("HEAD") : opt.range;
    std::vector<GitCommit> commits;
    if (!listGitCommits(opt.repo, out.range, opt.maxCommits, commits, error)) return false;
    if (commits.empty()) {
        error = "no commits in " + out.range;
        return false;
    }
    say(std::to_string(commits.size()) + " commits in " + out.range);

    // The state before the first commit.
    Snapshot prev;
    if (!commits.front().parent.empty()) {
        if (!loadGitRevision(opt.repo, commits.front().parent, opt.excludes, prev, error)) return false;
    } else {
        // The first commit of the repository: compare with nothing.
        if (!loadGitRevision(opt.repo, commits.front().id, opt.excludes, prev, error)) return false;
        prev.files.clear();
        prev.ownerFiles.clear();
        prev.ownerPaths.clear();
        prev.commit.clear();
    }
    prev.label = "base";
    for (size_t i = 0; i < commits.size(); ++i) {
        if (progress) progress(i, commits.size());
        HistoryStep step;
        step.commit = commits[i];
        Snapshot cur;
        if (!advanceGitRevision(prev, commits[i].id, opt.excludes, cur, step.files, error)) return false;
        cur.label = "head";
        if (!step.files.empty()) {
            step.analyzed = true;
            step.analysis = analyze(prev, cur, opt.impact);
            step.analysis.headPages.clear();
            step.analysis.impactEdges.clear();
            say(commits[i].shortId + " " + commits[i].subject + ": " + std::to_string(step.analysis.changes.size()) +
                " changes");
        }
        out.steps.push_back(std::move(step));
        prev = std::move(cur);
        prev.label = "base";
    }
    if (progress) progress(commits.size(), commits.size());
    return true;
}

}  // namespace imp
