// SPDX-License-Identifier: MIT
// dag2impact command line tool.
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "runner.hpp"
#include "util.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

const char* const kUsage = R"(dag2impact: the blast radius of a pull request for data pipelines

Compares two states of a project (DDL, SQL and Airflow DAGs) and shows which
changes break contracts, which tables and DAGs are downstream, and whether
CI should block the merge. Nothing is run and nothing is sent anywhere.

Usage:
  dag2impact --base DIR --head DIR [options]
  dag2impact --repo DIR --base REV [--head REV] [options]
  dag2impact --repo DIR --history [--base REV] [--head REV] [options]

States:
  --base DIR|REV           the state before the change: a folder, or with --repo a git
                           revision (branch, tag, commit), for example origin/main
  --head DIR|REV           the state after the change. With --repo the default is HEAD;
                           WORKTREE means the files on disk with uncommitted changes
  --repo DIR               git repository: both states are read from it without checkout
  -x, --exclude PATTERN    skip paths that contain the text or match * ? (repeatable)

History:
      --history            every commit of a branch against the one before it: a timeline of
                           contract and data changes, and the life of each table and column.
                           --head is the branch (default HEAD); --base REV starts the range
                           after REV (REV..HEAD). Writes history.md, history.json, history.html
      --max-commits N      the latest N first-parent commits (default 50, 0 = all)

Analysis:
  -m, --mode MODE          all (default), sql or dag: what the dependency graph is built from
  -d, --dialect NAME       clickhouse, postgres or greenplum, for DDL without clear marks
      --max-depth N        follow the graph at most N hops down (default: no limit)
      --owners FILE        owners.yml (table, DAG and path patterns -> owners) or a
                           CODEOWNERS file. By default owners.yml and CODEOWNERS of the
                           head are used when they exist

Output:
  -f, --format LIST        md,json,html,drawio (default: all four)
  -o, --output DIR         output folder (default: impact); "-" prints one format
                           (md if several are given)
      --impact-only        draw.io: keep only the affected nodes on the pipeline pages
  -D, --direction LR|TB    draw.io direction (default: LR)
      --lang en|ru         language of the reports (default: en)
      --fail-on LEVEL      breaking, warning or never (default): exit code 3 when the
                           changes reach this level. For CI gates
  -q, --quiet              print only errors
  -h, --help               this help
  -v, --version            version

Output files:
  impact.md                pull request comment: verdict, changes, blast radius, reviewers
  impact.json              the same for your own CI gates
  impact.html              report to read in a browser (light and dark)
  impact.drawio            the blast radius as a diagram: changed nodes red, 1 hop orange,
                           2+ hops yellow, the rest grey

Examples:
  dag2impact --base ./old --head ./new -o impact/
  dag2impact --repo . --base origin/main --head HEAD -f md -o -
  dag2impact --repo . --base origin/main --fail-on breaking
  dag2impact --repo . --history --head main --max-commits 200

Exit code: 0 no changes above --fail-on, 1 error, 2 bad arguments,
3 changes at the --fail-on level were found.
)";

int fail(const std::string& msg) {
    std::cerr << "dag2impact: " << msg << "\n(see dag2impact --help)\n";
    return imp::kExitUsage;
}

std::vector<std::string> splitList(const std::string& v) {
    std::vector<std::string> r;
    for (const auto& p : d2d::split(v, ',')) {
        std::string s = d2d::trim(p);
        if (!s.empty()) r.push_back(s);
    }
    return r;
}

#ifdef _WIN32
std::vector<std::string> utf8Args() {
    std::vector<std::string> out;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return out;
    for (int i = 0; i < argc; ++i) {
        int len = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(len > 0 ? static_cast<size_t>(len - 1) : 0, '\0');
        if (len > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &s[0], len, nullptr, nullptr);
        out.push_back(s);
    }
    LocalFree(argv);
    return out;
}
#endif

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> args = utf8Args();
    if (args.empty()) {
        for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
    }
#else
    std::vector<std::string> args(argv, argv + argc);
#endif
    imp::RunOptions opt;
    std::string base, head;
    bool quiet = false, headGiven = false, history = false;
    int maxCommits = 50;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&](std::string& out) -> bool {
            if (i + 1 >= args.size()) return false;
            out = args[++i];
            return true;
        };
        std::string v;
        if (a == "-h" || a == "--help" || a == "/?") {
            std::cout << kUsage;
            return 0;
        } else if (a == "-v" || a == "--version") {
            std::cout << "dag2impact " << imp::kVersion << "\n";
            return 0;
        } else if (a == "--base") {
            if (!value(base)) return fail("missing value for " + a);
        } else if (a == "--head") {
            if (!value(head)) return fail("missing value for " + a);
            headGiven = true;
        } else if (a == "--repo") {
            if (!value(opt.repo)) return fail("missing value for " + a);
        } else if (a == "-x" || a == "--exclude") {
            if (!value(v)) return fail("missing value for " + a);
            opt.excludes.push_back(v);
        } else if (a == "-m" || a == "--mode") {
            if (!value(v)) return fail("missing value for " + a);
            if (!d2d::parseMode(v, opt.impact.mode)) return fail("unknown mode: " + v + " (all, sql or dag)");
        } else if (a == "-d" || a == "--dialect") {
            if (!value(v)) return fail("missing value for " + a);
            if (!dq::parseDialect(v, opt.impact.dialect)) return fail("unknown dialect: " + v);
        } else if (a == "--max-depth") {
            if (!value(v)) return fail("missing value for " + a);
            try {
                opt.impact.maxDepth = std::stoi(v);
            } catch (...) {
                return fail("--max-depth needs a number");
            }
            if (opt.impact.maxDepth < 0) return fail("--max-depth needs a number >= 0");
        } else if (a == "--owners") {
            if (!value(opt.ownersFile)) return fail("missing value for " + a);
        } else if (a == "-f" || a == "--format") {
            if (!value(v)) return fail("missing value for " + a);
            opt.formats.clear();
            for (auto f : splitList(d2d::toLower(v))) {
                if (f == "all") {
                    opt.formats = {"md", "json", "html", "drawio"};
                    break;
                }
                if (f == "markdown") f = "md";
                if (f != "md" && f != "json" && f != "html" && f != "drawio") return fail("unknown format: " + f);
                opt.formats.push_back(f);
            }
            if (opt.formats.empty()) return fail("empty format list");
        } else if (a == "-o" || a == "--output") {
            if (!value(opt.output)) return fail("missing value for " + a);
        } else if (a == "--impact-only") {
            opt.impactOnly = true;
        } else if (a == "-D" || a == "--direction") {
            if (!value(v)) return fail("missing value for " + a);
            v = d2d::toUpper(v);
            if (v != "LR" && v != "TB") return fail("direction must be LR or TB");
            opt.leftToRight = v == "LR";
        } else if (a == "--lang") {
            if (!value(v)) return fail("missing value for " + a);
            v = d2d::toLower(v);
            if (v != "en" && v != "ru") return fail("unknown language: " + v + " (en or ru)");
            opt.lang = v;
        } else if (a == "--fail-on") {
            if (!value(v)) return fail("missing value for " + a);
            v = d2d::toLower(v);
            imp::Level l;
            if (v != "never" && (!imp::parseLevel(v, l) || l == imp::Level::Safe))
                return fail("--fail-on needs breaking, warning or never");
            opt.failOn = v;
        } else if (a == "--history") {
            history = true;
        } else if (a == "--max-commits") {
            if (!value(v)) return fail("missing value for " + a);
            try {
                maxCommits = std::stoi(v);
            } catch (...) {
                return fail("--max-commits needs a number");
            }
            if (maxCommits < 0) return fail("--max-commits needs a number >= 0");
        } else if (a == "-q" || a == "--quiet") {
            quiet = true;
        } else {
            return fail("unknown argument: " + a);
        }
    }
    if (history) {
        if (opt.repo.empty()) return fail("--history needs --repo");
        std::string range = headGiven ? head : std::string("HEAD");
        if (!base.empty()) range = base + ".." + range;
        imp::HistoryRun hr;
        std::string error;
        auto log = [&](const std::string& m) {
            if (!quiet) std::cerr << m << "\n";
        };
        if (imp::runHistory(opt, range, maxCommits, hr, error, log) != imp::kExitOk) {
            std::cerr << "dag2impact: " << error << "\n";
            return imp::kExitError;
        }
        if (opt.output == "-") {
            std::cout << hr.stdoutText;
            std::cout.flush();
        } else if (!quiet) {
            const auto& h = hr.history;
            std::cerr << range << ": " << h.steps.size() << " commits, " << h.stepsWith(imp::Level::Breaking)
                      << " with breaking changes (" << h.count(imp::Level::Breaking) << " breaking, "
                      << h.count(imp::Level::Warning) << " warnings, " << h.count(imp::Level::Safe) << " safe)\n";
            std::cerr << "Written to " << opt.output << ": " << hr.written.size() << " files\n";
        }
        return imp::kExitOk;
    }
    if (base.empty()) return fail("--base is needed");
    if (opt.repo.empty()) {
        if (!headGiven) return fail("--head DIR is needed (or use --repo with git revisions)");
        opt.baseDir = base;
        opt.headDir = head;
    } else {
        opt.baseRev = base;
        if (headGiven) opt.headRev = head;
    }

    imp::RunResult res;
    std::string error;
    auto log = [&](const std::string& m) {
        if (!quiet) std::cerr << m << "\n";
    };
    int rc = imp::run(opt, res, error, log);
    if (rc == imp::kExitError) {
        std::cerr << "dag2impact: " << error << "\n";
        return rc;
    }
    const imp::Analysis& an = res.analysis;
    if (!quiet) {
        for (const auto& w : an.warnings) std::cerr << "warning: " << w << "\n";
    }
    if (opt.output == "-") {
        std::cout << res.stdoutText;
        std::cout.flush();
    }
    if (!quiet) {
        std::cerr << res.baseName << " -> " << res.headName << ": " << imp::levelName(an.verdict) << " ("
                  << an.count(imp::Level::Breaking) << " breaking, " << an.count(imp::Level::Warning) << " warnings, "
                  << an.count(imp::Level::Safe) << " safe, " << an.broken.size() << " broken links)\n";
        std::cerr << "Affected: " << an.impacted.size() << " tables and DAGs, " << an.affectedFinals() << " final marts, "
                  << an.affectedDags() << " DAGs\n";
        if (opt.output != "-") std::cerr << "Written to " << opt.output << ": " << res.written.size() << " files\n";
        if (rc == imp::kExitFailOn) std::cerr << "Failing: the changes reach --fail-on " << opt.failOn << "\n";
    }
    return rc;
}
