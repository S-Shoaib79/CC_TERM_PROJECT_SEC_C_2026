// Compiler.cpp
#include "Compiler.h"

#include <algorithm>

#include "Lexer.h"
#include "Parser.h"
#include "Semantic.h"

DiagnosticList CompileResult::allDiagnostics() const {
    DiagnosticList all;
    all.insert(all.end(), lexicalErrors.begin(), lexicalErrors.end());
    all.insert(all.end(), syntaxErrors.begin(), syntaxErrors.end());
    all.insert(all.end(), semanticDiagnostics.begin(), semanticDiagnostics.end());
    std::stable_sort(all.begin(), all.end(),
                     [](const Diagnostic& a, const Diagnostic& b) { return a.line < b.line; });
    return all;
}

CompileResult compileSource(const std::string& source) {
    CompileResult r;

    Lexer lexer(source);
    r.tokens = lexer.tokenize();
    r.lexicalErrors = lexer.errors();

    Parser parser(r.tokens);
    r.tree = parser.parseProgram();
    r.syntaxErrors = parser.errors();

    if (r.lexicalErrors.empty() && r.syntaxErrors.empty()) {
        r.symbols = std::make_unique<SymbolTable>();
        SemanticAnalyzer sema(*r.symbols);
        sema.analyze(r.tree.get());
        r.semanticDiagnostics = sema.diagnostics();
        r.semanticRan = true;
    }

    if (r.semanticRan && r.errorCount() == 0) {
        TacGenerator gen;
        r.tac = gen.generate(r.tree.get());
        r.tacGenerated = true;
    }
    return r;
}
