// Compiler.h - runs the front-end phases in order and collects their output.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Diagnostics.h"
#include "ParseTree.h"
#include "SymbolTable.h"
#include "TacGenerator.h"
#include "Token.h"

struct CompileResult {
    std::vector<Token> tokens;
    NodePtr tree;
    std::unique_ptr<SymbolTable> symbols;   // null when semantic analysis was skipped
    std::vector<Quad> tac;                  // empty when code generation was skipped

    DiagnosticList lexicalErrors;
    DiagnosticList syntaxErrors;
    DiagnosticList semanticDiagnostics;     // errors and warnings

    bool semanticRan = false;
    bool tacGenerated = false;

    int errorCount() const {
        return countErrors(lexicalErrors) + countErrors(syntaxErrors) + countErrors(semanticDiagnostics);
    }
    DiagnosticList allDiagnostics() const;  // every phase, sorted by line
};

// Pipeline:
//   1. Lexical analysis   - always runs.
//   2. Syntax analysis    - always runs (the lexer recovers from bad lexemes).
//   3. Semantic analysis  - runs only when phases 1-2 found no errors, because
//                           a tree repaired by error recovery would produce
//                           misleading semantic errors.
//   4. TAC generation     - runs only when the program has no errors at all.
CompileResult compileSource(const std::string& source);
