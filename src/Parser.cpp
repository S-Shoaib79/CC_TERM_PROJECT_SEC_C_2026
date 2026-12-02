// Parser.cpp - recursive-descent parser for SmartLang.
//
// Grammar (EBNF). Every alternative is chosen by one token of look-ahead,
// except a cast "(" type ")" which needs two, and the statement forms that
// start with an identifier, which look at the second token (= ++ -- or ( ).
//
//   program        -> { topLevelDecl } EOF
//   topLevelDecl   -> functionDecl | varDecl
//   functionDecl   -> type IDENT "(" [ paramList ] ")" block
//   paramList      -> param { "," param }
//   param          -> type IDENT
//   varDecl        -> [ "const" ] type declarator { "," declarator } ";"
//   declarator     -> IDENT [ "=" expression ]
//   type           -> "int" | "float" | "char" | "bool"
//   block          -> "{" { statement } "}"
//   statement      -> varDecl | ifStmt | whileStmt | forStmt | returnStmt
//                   | block | simpleStmt ";" | ";"
//   ifStmt         -> "if" "(" expression ")" block [ "else" ( ifStmt | block ) ]
//   whileStmt      -> "while" "(" expression ")" block
//   forStmt        -> "for" "(" [ forInit ] ";" expression ";" [ simpleStmt ] ")" block
//   forInit        -> [ "const" ] type declarator { "," declarator } | simpleStmt
//   returnStmt     -> "return" [ expression ] ";"
//   simpleStmt     -> IDENT "=" expression | IDENT ( "++" | "--" ) | call
//   expression     -> orExpr
//   orExpr         -> andExpr { "||" andExpr }
//   andExpr        -> eqExpr { "&&" eqExpr }
//   eqExpr         -> relExpr { ( "==" | "!=" ) relExpr }
//   relExpr        -> addExpr { ( "<" | "<=" | ">" | ">=" ) addExpr }
//   addExpr        -> mulExpr { ( "+" | "-" ) mulExpr }
//   mulExpr        -> unary { ( "*" | "/" | "%" ) unary }
//   unary          -> ( "-" | "!" ) unary | primary
//   primary        -> INT_LIT | FLOAT_LIT | CHAR_LIT | "true" | "false"
//                   | IDENT | call | "(" type ")" unary | "(" expression ")"
//   call           -> IDENT "(" [ expression { "," expression } ] ")"
//
// Error recovery is panic mode: a syntax error throws ParseError, which is
// caught at the statement (or top-level declaration) boundary; the parser then
// skips tokens up to a synchronising token (';', '}', or a token that starts a
// statement) and continues. Conditions and for-loop headers recover locally by
// skipping to the closing ')' so the loop / if body is still parsed.
#include "Parser.h"

#include <algorithm>

Parser::Parser(const std::vector<Token>& tokens) : toks_(tokens) {}

// ------------------------------------------------------------------ helpers

const Token& Parser::peekTok(size_t k) const {
    return toks_[std::min(pos_ + k, toks_.size() - 1)];
}

const Token& Parser::advance() {
    const Token& t = toks_[pos_];
    if (!atEnd()) ++pos_;
    return t;
}

static bool isPunct(const Token& t) {
    return t.type == TokenType::Keyword || t.type == TokenType::Operator ||
           t.type == TokenType::Delimiter;
}

bool Parser::is(const char* lexeme) const { return isPunct(cur()) && cur().lexeme == lexeme; }

bool Parser::isAt(size_t k, const char* lexeme) const {
    const Token& t = peekTok(k);
    return isPunct(t) && t.lexeme == lexeme;
}

bool Parser::match(const char* lexeme) {
    if (!is(lexeme)) return false;
    advance();
    return true;
}

std::string Parser::describe(const Token& t) const {
    if (t.type == TokenType::EndOfFile) return "end of file";
    return "'" + t.lexeme + "'";
}

void Parser::fail(int line, const std::string& message) {
    // Report at most one error per token position (stops error cascades).
    if (pos_ != lastErrorPos_) {
        errors_.push_back(Diagnostic{"Syntax", line, message, Severity::Error});
        lastErrorPos_ = pos_;
    }
    throw ParseError{};
}

const Token& Parser::expect(const char* lexeme, const std::string& context) {
    if (is(lexeme)) return advance();
    std::string want = lexeme;
    // A missing ';' or ')' belongs to the statement that just ended, and a
    // token missing at end of file belongs to the last line of code.
    bool usePrev = pos_ > 0 && (want == ";" || want == ")" || atEnd());
    int line = usePrev ? prev().line : cur().line;
    fail(line, "expected '" + want + "' " + context + ", found " + describe(cur()));
}

const Token& Parser::expectIdentifier(const std::string& context) {
    if (cur().type == TokenType::Identifier) return advance();
    std::string found = describe(cur());
    if (cur().type == TokenType::Keyword) found += " (a reserved keyword)";
    fail(cur().line, "expected an identifier " + context + ", found " + found);
}

bool Parser::atTypeKeyword() const {
    return cur().type == TokenType::Keyword && isTypeName(cur().lexeme);
}

bool Parser::atStatementStart() const {
    if (is("{") || is("if") || is("while") || is("for") || is("return") || is("const") || atTypeKeyword())
        return true;
    // "x = ...", "x++" or "f(...)" at the start of a new line also begins a
    // statement (typically after a missing ';' on the previous line).
    return cur().type == TokenType::Identifier && pos_ > 0 && cur().line > prev().line &&
           (isAt(1, "=") || isAt(1, "(") || isAt(1, "++") || isAt(1, "--"));
}

// ----------------------------------------------------------------- recovery

// stmtStart is where the failed statement began. If the error was detected
// on the first token of the NEXT statement (e.g. a missing ';'), that token
// is kept, so the next statement is parsed normally.
void Parser::syncStatement(size_t stmtStart) {
    size_t start = pos_;
    if (pos_ > stmtStart && atStatementStart()) return;
    while (!atEnd()) {
        if (is(";")) {
            advance();
            return;
        }
        if (is("}")) return;
        if (pos_ > start && atStatementStart()) return;
        advance();
    }
}

void Parser::syncTopLevel(size_t declStart) {
    size_t start = pos_;
    if (pos_ > declStart && (atTypeKeyword() || is("const"))) return;
    while (!atEnd()) {
        if (is("{")) {                 // skip a whole (broken) function body
            int depth = 0;
            while (!atEnd()) {
                if (is("{")) ++depth;
                if (is("}") && --depth == 0) {
                    advance();
                    return;
                }
                advance();
            }
            return;
        }
        if (is(";")) {
            advance();
            return;
        }
        if (pos_ > start && (atTypeKeyword() || is("const"))) return;
        advance();
    }
}

// Skips to just past the ')' that closes the current parenthesis level.
// Stops early (without consuming) at '{' and, unless inside a for-header,
// at ';' so that a missing ')' does not swallow the statement body.
void Parser::skipPast(const char* closer, const char* opener) {
    bool forHeader = std::string(opener) == "for(";
    int depth = 0;
    while (!atEnd()) {
        if (is("(")) {
            ++depth;
        } else if (is(closer)) {
            if (depth == 0) {
                advance();
                return;
            }
            --depth;
        } else if (is("{") || (!forHeader && is(";"))) {
            return;
        }
        advance();
    }
}

// ------------------------------------------------------------ declarations

NodePtr Parser::parseProgram() {
    auto program = makeNode(NodeKind::Program, 1);
    while (!atEnd()) {
        size_t start = pos_;
        try {
            program->add(parseTopLevel());
        } catch (const ParseError&) {
            syncTopLevel(start);
            if (pos_ == start) advance();
        }
    }
    return program;
}

NodePtr Parser::parseTopLevel() {
    int line = cur().line;
    bool isConst = match("const");
    if (!atTypeKeyword()) {
        fail(cur().line, "expected a type (int, float, char, bool) to start a declaration, found " +
                             describe(cur()));
    }
    std::string type = advance().lexeme;
    Token name = expectIdentifier("after type '" + type + "'");
    if (is("(")) {
        if (isConst) fail(line, "a function cannot be declared 'const'");
        return parseFunction(type, name, line);
    }
    return parseVarDeclRest(isConst, type, name, line, true);
}

NodePtr Parser::parseFunction(const std::string& type, const Token& name, int line) {
    auto fn = makeNode(NodeKind::FunctionDecl, line);
    fn->value = name.lexeme;
    fn->declType = type;
    advance();  // '('
    try {
        fn->add(parseParamList());
        expect(")", "to close the parameter list of '" + name.lexeme + "'");
    } catch (const ParseError&) {
        while (!atEnd() && !is(")") && !is("{")) advance();
        match(")");
        if (fn->children.empty()) fn->add(makeNode(NodeKind::ParamList, line));
    }
    fn->add(parseBlock());
    return fn;
}

NodePtr Parser::parseParamList() {
    auto list = makeNode(NodeKind::ParamList, cur().line);
    if (is(")")) return list;
    do {
        if (!atTypeKeyword()) fail(cur().line, "expected a parameter type, found " + describe(cur()));
        auto p = makeNode(NodeKind::Param, cur().line);
        p->declType = advance().lexeme;
        p->value = expectIdentifier("as parameter name").lexeme;
        list->add(std::move(p));
    } while (match(","));
    return list;
}

NodePtr Parser::parseVarDeclRest(bool isConst, const std::string& type, const Token& firstName,
                                 int line, bool requireSemicolon) {
    auto decl = makeNode(NodeKind::VarDecl, line);
    decl->isConst = isConst;
    decl->declType = type;
    Token name = firstName;
    while (true) {
        auto d = makeNode(NodeKind::Declarator, name.line);
        d->value = name.lexeme;
        if (match("=")) d->add(parseExpression());
        decl->add(std::move(d));
        if (!match(",")) break;
        name = expectIdentifier("after ',' in declaration");
    }
    if (requireSemicolon) expect(";", "after variable declaration");
    return decl;
}

NodePtr Parser::parseLocalVarDecl(bool requireSemicolon) {
    int line = cur().line;
    bool isConst = match("const");
    if (!atTypeKeyword()) fail(cur().line, "expected a type after 'const', found " + describe(cur()));
    std::string type = advance().lexeme;
    Token name = expectIdentifier("after type '" + type + "'");
    if (is("(")) {
        fail(cur().line, "nested function declarations are not allowed ('" + name.lexeme +
                             "' must be declared at global level)");
    }
    return parseVarDeclRest(isConst, type, name, line, requireSemicolon);
}

// -------------------------------------------------------------- statements

NodePtr Parser::parseBlock() {
    auto block = makeNode(NodeKind::Block, cur().line);
    expect("{", "to open a block");
    while (!is("}") && !atEnd()) {
        size_t start = pos_;
        try {
            if (auto s = parseStatement()) block->add(std::move(s));
        } catch (const ParseError&) {
            syncStatement(start);
            if (pos_ == start) advance();
        }
    }
    expect("}", "to close the block opened on line " + std::to_string(block->line));
    return block;
}

NodePtr Parser::parseStatement() {
    if (is("{")) return parseBlock();
    if (is("if")) return parseIf();
    if (is("while")) return parseWhile();
    if (is("for")) return parseFor();
    if (is("return")) return parseReturn();
    if (is("const") || atTypeKeyword()) return parseLocalVarDecl(true);
    if (cur().type == TokenType::Identifier) return parseSimpleStatement(true);
    if (is(";")) {  // empty statement
        advance();
        return nullptr;
    }
    if (is("else")) fail(cur().line, "'else' without a matching 'if'");
    fail(cur().line, "unexpected " + describe(cur()) + " at the start of a statement");
}

NodePtr Parser::parseCondition(const std::string& keyword) {
    int line = cur().line;
    expect("(", "after '" + keyword + "'");
    NodePtr cond;
    try {
        cond = parseExpression();
        expect(")", "after the " + keyword + " condition");
    } catch (const ParseError&) {
        skipPast(")", "(");
        if (!cond) {
            cond = makeNode(NodeKind::BoolLit, line);
            cond->value = "true";
        }
    }
    return cond;
}

NodePtr Parser::parseIf() {
    auto n = makeNode(NodeKind::If, cur().line);
    advance();
    n->add(parseCondition("if"));
    n->add(parseBlock());
    if (match("else")) {
        if (is("if"))
            n->add(parseIf());
        else
            n->add(parseBlock());
    }
    return n;
}

NodePtr Parser::parseWhile() {
    auto n = makeNode(NodeKind::While, cur().line);
    advance();
    n->add(parseCondition("while"));
    n->add(parseBlock());
    return n;
}

NodePtr Parser::parseFor() {
    auto n = makeNode(NodeKind::For, cur().line);
    advance();
    expect("(", "after 'for'");
    try {
        if (is(";"))
            n->add(makeNode(NodeKind::Empty, cur().line));
        else if (is("const") || atTypeKeyword())
            n->add(parseLocalVarDecl(false));
        else
            n->add(parseSimpleStatement(false));
        expect(";", "after the for-loop initialization");
        n->add(parseExpression());
        expect(";", "after the for-loop condition");
        if (is(")"))
            n->add(makeNode(NodeKind::Empty, cur().line));
        else
            n->add(parseSimpleStatement(false));
        expect(")", "to close the for-loop header");
    } catch (const ParseError&) {
        skipPast(")", "for(");
        while (n->children.size() < 3) n->add(makeNode(NodeKind::Empty, n->line));
    }
    n->add(parseBlock());
    return n;
}

NodePtr Parser::parseReturn() {
    auto n = makeNode(NodeKind::Return, cur().line);
    advance();
    if (!is(";")) n->add(parseExpression());
    expect(";", "after return statement");
    return n;
}

NodePtr Parser::parseSimpleStatement(bool requireSemicolon) {
    if (cur().type != TokenType::Identifier) {
        fail(cur().line, "expected an assignment, '++'/'--' or a function call, found " +
                             describe(cur()));
    }
    Token name = cur();
    NodePtr n;
    if (isAt(1, "=")) {
        advance();
        advance();
        n = makeNode(NodeKind::Assign, name.line);
        n->value = name.lexeme;
        n->add(parseExpression());
    } else if (isAt(1, "++") || isAt(1, "--")) {
        advance();
        n = makeNode(NodeKind::IncDec, name.line);
        n->value = name.lexeme;
        n->op = advance().lexeme;
    } else if (isAt(1, "(")) {
        advance();
        n = makeNode(NodeKind::CallStmt, name.line);
        n->add(parseCall(name));
    } else {
        fail(name.line, "expected '=', '++', '--' or '(' after identifier '" + name.lexeme +
                            "', found " + describe(peekTok(1)));
    }
    if (requireSemicolon) expect(";", "after statement");
    return n;
}

// ------------------------------------------------------------- expressions

NodePtr Parser::makeBinary(const Token& op, NodePtr left, NodePtr right) {
    auto n = makeNode(NodeKind::Binary, op.line);
    n->op = op.lexeme;
    n->add(std::move(left));
    n->add(std::move(right));
    return n;
}

NodePtr Parser::parseExpression() { return parseOr(); }

NodePtr Parser::parseOr() {
    auto left = parseAnd();
    while (is("||")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseAnd());
    }
    return left;
}

NodePtr Parser::parseAnd() {
    auto left = parseEquality();
    while (is("&&")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseEquality());
    }
    return left;
}

NodePtr Parser::parseEquality() {
    auto left = parseRelational();
    while (is("==") || is("!=")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseRelational());
    }
    return left;
}

NodePtr Parser::parseRelational() {
    auto left = parseAdditive();
    while (is("<") || is("<=") || is(">") || is(">=")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseAdditive());
    }
    return left;
}

NodePtr Parser::parseAdditive() {
    auto left = parseMultiplicative();
    while (is("+") || is("-")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseMultiplicative());
    }
    return left;
}

NodePtr Parser::parseMultiplicative() {
    auto left = parseUnary();
    while (is("*") || is("/") || is("%")) {
        Token op = advance();
        left = makeBinary(op, std::move(left), parseUnary());
    }
    return left;
}

NodePtr Parser::parseUnary() {
    if (is("-") || is("!")) {
        Token op = advance();
        auto n = makeNode(NodeKind::Unary, op.line);
        n->op = op.lexeme;
        n->add(parseUnary());
        return n;
    }
    return parsePrimary();
}

NodePtr Parser::parsePrimary() {
    Token t = cur();
    switch (t.type) {
        case TokenType::IntLiteral:
        case TokenType::FloatLiteral:
        case TokenType::CharLiteral: {
            advance();
            NodeKind k = t.type == TokenType::IntLiteral     ? NodeKind::IntLit
                         : t.type == TokenType::FloatLiteral ? NodeKind::FloatLit
                                                             : NodeKind::CharLit;
            auto n = makeNode(k, t.line);
            n->value = t.lexeme;
            return n;
        }
        case TokenType::Identifier: {
            advance();
            if (is("(")) return parseCall(t);
            auto n = makeNode(NodeKind::Identifier, t.line);
            n->value = t.lexeme;
            return n;
        }
        default:
            break;
    }
    if (is("true") || is("false")) {
        advance();
        auto n = makeNode(NodeKind::BoolLit, t.line);
        n->value = t.lexeme;
        return n;
    }
    if (is("(")) {
        const Token& next = peekTok(1);
        if (next.type == TokenType::Keyword && isTypeName(next.lexeme) && isAt(2, ")")) {
            advance();
            auto n = makeNode(NodeKind::Cast, t.line);
            n->declType = advance().lexeme;
            advance();
            n->add(parseUnary());
            return n;
        }
        advance();
        auto e = parseExpression();
        expect(")", "to close the parenthesised expression");
        return e;
    }
    fail(t.line, "expected an expression, found " + describe(t));
}

NodePtr Parser::parseCall(const Token& name) {
    auto call = makeNode(NodeKind::Call, name.line);
    call->value = name.lexeme;
    advance();  // '('
    if (!is(")")) {
        do {
            call->add(parseExpression());
        } while (match(","));
    }
    expect(")", "to close the argument list of '" + name.lexeme + "'");
    return call;
}
