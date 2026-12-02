// Diagnostics.h - error / warning records shared by every compiler phase.
#pragma once

#include <string>
#include <vector>

enum class Severity { Error, Warning };

struct Diagnostic {
    std::string phase;      // "Lexical", "Syntax" or "Semantic"
    int line = 0;
    std::string message;
    Severity severity = Severity::Error;

    std::string str() const {
        return phase + (severity == Severity::Error ? " error" : " warning") +
               " (line " + std::to_string(line) + "): " + message;
    }
};

using DiagnosticList = std::vector<Diagnostic>;

inline int countErrors(const DiagnosticList& list) {
    int n = 0;
    for (const auto& d : list)
        if (d.severity == Severity::Error) ++n;
    return n;
}
