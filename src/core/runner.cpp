// SPDX-License-Identifier: MIT
#include "runner.hpp"

#include <filesystem>

#include "drawio.hpp"
#include "util.hpp"

#ifndef DAG2IMPACT_VERSION
#define DAG2IMPACT_VERSION "0.0.0"
#endif

namespace fs = std::filesystem;

namespace imp {

const char* const kVersion = DAG2IMPACT_VERSION;

namespace {

std::string stateName(const Snapshot& s, const std::string& given) {
    if (s.rev.empty()) return given;
    if (s.rev == "WORKTREE") return "working tree";
    std::string r = s.rev;
    if (!s.commit.empty() && d2d::toLower(s.commit.substr(0, 7)) != d2d::toLower(r.substr(0, 7))) r += " (" + s.commit.substr(0, 7) + ")";
    return r;
}

std::string folderName(const std::string& dir) {
    fs::path p = d2d::pathFromUtf8(dir);
    std::string n = d2d::pathToUtf8(p.filename());
    if (n.empty() || n == ".") n = d2d::pathToUtf8(p.parent_path().filename());
    return n.empty() ? dir : n;
}

}  // namespace

bool analyzeRun(const RunOptions& opt, RunResult& res, std::string& error, const LogFn& log) {
    Snapshot base, head;
    base.label = "base";
    head.label = "head";
    if (!opt.repo.empty()) {
        if (opt.baseRev.empty()) {
            error = "--base REV is needed with --repo";
            return false;
        }
        if (log) log("reading " + opt.baseRev + " from " + opt.repo);
        if (!loadGitRevision(opt.repo, opt.baseRev, opt.excludes, base, error)) return false;
        if (log) log("reading " + (opt.headRev.empty() ? std::string("the working tree") : opt.headRev));
        if (!loadGitRevision(opt.repo, opt.headRev, opt.excludes, head, error)) return false;
        res.baseName = stateName(base, opt.baseRev);
        res.headName = stateName(head, opt.headRev);
    } else {
        if (opt.baseDir.empty() || opt.headDir.empty()) {
            error = "give --base DIR and --head DIR, or --repo DIR --base REV [--head REV]";
            return false;
        }
        if (!loadFolder(opt.baseDir, opt.excludes, base, error)) return false;
        if (!loadFolder(opt.headDir, opt.excludes, head, error)) return false;
        res.baseName = folderName(opt.baseDir);
        res.headName = folderName(opt.headDir);
        if (res.baseName == res.headName) {
            res.baseName = "base";
            res.headName = "head";
        }
    }
    ImpactOptions io = opt.impact;
    if (!opt.ownersFile.empty()) {
        if (!d2d::readTextFile(d2d::pathFromUtf8(opt.ownersFile), io.ownersText)) {
            error = "cannot read " + opt.ownersFile;
            return false;
        }
        io.ownersPath = opt.ownersFile;
    }
    res.analysis = analyze(base, head, io, log);
    res.report.lang = opt.lang;
    res.report.base = res.baseName;
    res.report.head = res.headName;
    res.report.version = kVersion;
    return true;
}

void renderReports(const RunOptions& opt, RunResult& res) {
    res.files.clear();
    for (const auto& f : opt.formats) {
        OutputFile o;
        o.format = f;
        if (f == "md") {
            o.path = "impact.md";
            o.text = renderMarkdown(res.analysis, res.report);
        } else if (f == "json") {
            o.path = "impact.json";
            o.text = renderJsonReport(res.analysis, res.report);
        } else if (f == "html") {
            o.path = "impact.html";
            o.text = renderHtml(res.analysis, res.report);
        } else if (f == "drawio") {
            o.path = "impact.drawio";
            o.text = renderImpactDrawio(res.analysis, opt.impactOnly, opt.lang, opt.leftToRight);
        } else {
            continue;
        }
        res.files.push_back(std::move(o));
    }
}

bool writeReports(const RunResult& res, const std::string& folder, std::vector<std::string>& written, std::string& error) {
    fs::path dir = d2d::pathFromUtf8(folder);
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (const auto& f : res.files) {
        fs::path p = dir / d2d::pathFromUtf8(f.path);
        if (!d2d::writeTextFile(p, f.text)) {
            error = "cannot write " + d2d::pathToUtf8(p);
            return false;
        }
        written.push_back(d2d::pathToUtf8(p));
    }
    return true;
}

void renderHistoryReports(const RunOptions& opt, HistoryRun& res) {
    ReportOptions ro;
    ro.lang = opt.lang;
    ro.version = kVersion;
    res.files.clear();
    for (const auto& f : opt.formats) {
        OutputFile o;
        o.format = f;
        if (f == "md") {
            o.path = "history.md";
            o.text = renderHistoryMarkdown(res.history, ro);
        } else if (f == "json") {
            o.path = "history.json";
            o.text = renderHistoryJson(res.history, ro);
        } else if (f == "html") {
            o.path = "history.html";
            o.text = renderHistoryHtml(res.history, ro);
        } else {
            continue;
        }
        res.files.push_back(std::move(o));
    }
}

int runHistory(const RunOptions& opt, const std::string& range, int maxCommits, HistoryRun& res, std::string& error,
               const LogFn& log, const HistoryProgress& progress) {
    if (opt.repo.empty()) {
        error = "the history needs a git repository (--repo)";
        return kExitError;
    }
    HistoryOptions ho;
    ho.repo = opt.repo;
    ho.range = range;
    ho.maxCommits = maxCommits;
    ho.excludes = opt.excludes;
    ho.impact = opt.impact;
    if (!opt.ownersFile.empty()) {
        if (!d2d::readTextFile(d2d::pathFromUtf8(opt.ownersFile), ho.impact.ownersText)) {
            error = "cannot read " + opt.ownersFile;
            return kExitError;
        }
        ho.impact.ownersPath = opt.ownersFile;
    }
    if (!analyzeHistory(ho, res.history, error, log, progress)) return kExitError;
    RunOptions ro = opt;
    if (opt.output == "-") {
        std::string pick = "md";
        for (const auto& f : opt.formats) {
            if (opt.formats.size() == 1 && (f == "json" || f == "html")) pick = f;
        }
        ro.formats = {pick};
    }
    renderHistoryReports(ro, res);
    if (opt.output == "-") {
        res.stdoutText = res.files.empty() ? std::string() : res.files[0].text;
        return kExitOk;
    }
    RunResult tmp;
    tmp.files = res.files;
    if (!writeReports(tmp, opt.output, res.written, error)) return kExitError;
    return kExitOk;
}

int run(const RunOptions& opt, RunResult& res, std::string& error, const LogFn& log) {
    if (!analyzeRun(opt, res, error, log)) return kExitError;
    RunOptions ro = opt;
    if (opt.output == "-" && ro.formats.size() != 1) ro.formats = {"md"};
    renderReports(ro, res);
    if (opt.output == "-") {
        res.stdoutText = res.files.empty() ? std::string() : res.files[0].text;
    } else if (!writeReports(res, opt.output, res.written, error)) {
        return kExitError;
    }
    res.exitCode = kExitOk;
    Level limit;
    if (!opt.failOn.empty() && opt.failOn != "never" && parseLevel(opt.failOn, limit) && !res.analysis.changes.empty() &&
        res.analysis.verdict >= limit && !(limit == Level::Safe && res.analysis.changes.empty()))
        res.exitCode = kExitFailOn;
    return res.exitCode;
}

}  // namespace imp
