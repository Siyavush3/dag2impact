// SPDX-License-Identifier: MIT
// The whole run: read both states, analyze, write the reports. Used by the command line tool and the app.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "impact.hpp"
#include "report.hpp"

namespace imp {

extern const char* const kVersion;

// Exit codes of the command line tool.
enum ExitCode { kExitOk = 0, kExitError = 1, kExitUsage = 2, kExitFailOn = 3 };

struct RunOptions {
    // Two folders, or a repository with two revisions.
    std::string baseDir, headDir;
    std::string repo, baseRev, headRev = "HEAD";
    std::vector<std::string> excludes;
    std::string ownersFile;
    ImpactOptions impact;
    std::vector<std::string> formats = {"md", "json", "html", "drawio"};
    std::string output = "impact";  // folder, or "-" to print one format
    std::string lang = "en";
    bool impactOnly = false;  // draw.io: only the affected nodes
    bool leftToRight = true;
    // Fail (exit code 3) when the verdict is at least this level. Empty: never.
    std::string failOn;
};

struct OutputFile {
    std::string path;    // relative to the output folder
    std::string format;  // md, json, html, drawio
    std::string text;
};

struct RunResult {
    Analysis analysis;
    ReportOptions report;
    std::vector<OutputFile> files;
    std::vector<std::string> written;  // full paths
    std::string stdoutText;
    std::string baseName, headName;  // how the states are named in the reports
    int exitCode = kExitOk;
};

using LogFn = d2d::LogFn;

// Reads both states and analyzes them. Returns false and sets `error` if a state cannot be read.
bool analyzeRun(const RunOptions& opt, RunResult& res, std::string& error, const LogFn& log);

// Renders the reports into res.files (no disk access).
void renderReports(const RunOptions& opt, RunResult& res);

// Writes res.files into `folder`.
bool writeReports(const RunResult& res, const std::string& folder, std::vector<std::string>& written, std::string& error);

// Everything: analyze, render, write (or print for "-"), and the exit code.
int run(const RunOptions& opt, RunResult& res, std::string& error, const LogFn& log);

}  // namespace imp
