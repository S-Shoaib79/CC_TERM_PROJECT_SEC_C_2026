// Parser.h - recursive-descent (LL(1)) parser that builds the parse tree.
#pragma once

#include <vector>

#include "Diagnostics.h"
#include "ParseTree.h"
#include "Token.h"

class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens);

    // Always returns a Program node. Syntax errors are recorded in errors()
    // and the parser recovers (panic mode) so later errors are reported too.
    NodePtr parseProgram();

    const DiagnosticList& errors() const { return errors_; }

private:
    struct ParseError {};   // thrown to unwind to the nearest recovery point

    const std::vector<Token>& toks_;
    size_t pos_ = 0;
    DiagnosticList errors_;
    size_t lastErrorPos_ = static_cast<size_t>(-1);

    // ---- token helpers ----
    const Token& cur() const { return toks_[pos_]; }
    const Token& peekTok(size_t k) const;
    const Token& prev() const { return toks_[pos_ ? pos_ - 1 : 0]; }
    bool atEnd() const { return cur().type == TokenType::EndOfFile; }
    const Token& advance();
    bool is(const char* lexeme) const;          // keyword / operator / delimiter
    bool isAt(size_t k, const char* lexeme) const;
    bool match(const char* lexeme);
    const Token& expect(const char* lexeme, const std::string& context);
    const Token& expectIdentifier(const std::string& context);
    bool atTypeKeyword() const;
    bool atStatementStart() const;

    [[noreturn]] void fail(int line, const std::string& message);
    std::string describe(const Token& t) const;

    // ---- recovery ----
    void syncStatement(size_t stmtStart);
    void syncTopLevel(size_t declStart);
    void skipPast(const char* closer, const char* opener);

    // ---- grammar ----
    NodePtr parseTopLevel();
    NodePtr parseFunction(const std::string& type, const Token& name, int line);
    NodePtr parseParamList();
    NodePtr parseVarDeclRest(bool isConst, const std::string& type, const Token& firstName,
                             int line, bool requireSemicolon);
    NodePtr parseLocalVarDecl(bool requireSemicolon);
    NodePtr parseBlock();
    NodePtr parseStatement();
    NodePtr parseIf();
    NodePtr parseWhile();
    NodePtr parseFor();
    NodePtr parseReturn();
    NodePtr parseSimpleStatement(bool requireSemicolon);
    NodePtr parseCondition(const std::string& keyword);

    NodePtr parseExpression();
    NodePtr parseOr();
    NodePtr parseAnd();
    NodePtr parseEquality();
    NodePtr parseRelational();
    NodePtr parseAdditive();
    NodePtr parseMultiplicative();
    NodePtr parseUnary();
    NodePtr parsePrimary();
    NodePtr parseCall(const Token& name);
    NodePtr makeBinary(const Token& op, NodePtr left, NodePtr right);
};
