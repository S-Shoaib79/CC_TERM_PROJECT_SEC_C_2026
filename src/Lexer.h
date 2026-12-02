// Lexer.h - hand-written scanner for SmartLang.
#pragma once

#include <string>
#include <vector>

#include "Diagnostics.h"
#include "Token.h"

class Lexer {
public:
    static constexpr size_t kMaxIdentifierLength = 31;

    explicit Lexer(std::string source);

    // Scans the whole file. Invalid lexemes are reported in errors() and
    // scanning continues with the next character, so every bad token in the
    // file is reported in one run.
    std::vector<Token> tokenize();

    const DiagnosticList& errors() const { return errors_; }

private:
    std::string src_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
    std::vector<Token> tokens_;
    DiagnosticList errors_;

    bool atEnd() const { return pos_ >= src_.size(); }
    char peek(size_t ahead = 0) const;
    char advance();
    void addToken(TokenType type, const std::string& lexeme, int line, int col);
    void error(int line, const std::string& message);

    void skipWhitespaceAndComments();
    void scanNumber();
    void scanIdentifier();
    void scanCharLiteral();
    void scanStringLiteral();
    void scanOperatorOrDelimiter();
};
