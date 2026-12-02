// Lexer.cpp - converts SmartLang source text into a token stream.
//
// The scanner is a hand-coded DFA: the first character of a lexeme decides
// which scan* routine runs, and that routine consumes the longest valid
// lexeme (maximal munch). Lexical errors are recorded with their line number
// and scanning resumes, so one run reports every invalid token in the file.
#include "Lexer.h"

#include <cctype>
#include <cstdio>

namespace {

bool isIdentStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool isIdentChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

std::string printable(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    if (u >= 32 && u < 127) return std::string(1, c);
    char buf[16];
    std::snprintf(buf, sizeof buf, "\\x%02X", u);
    return buf;
}

}  // namespace

Lexer::Lexer(std::string source) : src_(std::move(source)) {}

char Lexer::peek(size_t ahead) const {
    return pos_ + ahead < src_.size() ? src_[pos_ + ahead] : '\0';
}

char Lexer::advance() {
    char c = src_[pos_++];
    if (c == '\n') {
        ++line_;
        col_ = 1;
    } else {
        ++col_;
    }
    return c;
}

void Lexer::addToken(TokenType type, const std::string& lexeme, int line, int col) {
    tokens_.push_back(Token{type, lexeme, line, col});
}

void Lexer::error(int line, const std::string& message) {
    errors_.push_back(Diagnostic{"Lexical", line, message, Severity::Error});
}

std::vector<Token> Lexer::tokenize() {
    tokens_.clear();
    errors_.clear();
    while (true) {
        skipWhitespaceAndComments();
        if (atEnd()) break;
        char c = peek();
        if (isDigit(c))
            scanNumber();
        else if (isIdentStart(c))
            scanIdentifier();
        else if (c == '\'')
            scanCharLiteral();
        else if (c == '"')
            scanStringLiteral();
        else
            scanOperatorOrDelimiter();
    }
    addToken(TokenType::EndOfFile, "<EOF>", line_, col_);
    return tokens_;
}

void Lexer::skipWhitespaceAndComments() {
    while (!atEnd()) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
        } else if (c == '/' && peek(1) == '/') {
            while (!atEnd() && peek() != '\n') advance();
        } else if (c == '/' && peek(1) == '*') {
            int startLine = line_;
            advance();
            advance();
            bool closed = false;
            while (!atEnd()) {
                if (peek() == '*' && peek(1) == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) error(startLine, "unterminated block comment (missing '*/')");
        } else {
            break;
        }
    }
}

// Numbers. The scanner consumes the maximal run of letters, digits, '_' and
// '.', then validates it, so "12abc", "1.2.3" and "3." each become ONE
// reported error instead of a cascade of smaller tokens.
void Lexer::scanNumber() {
    int line = line_, col = col_;
    std::string lex;
    while (!atEnd() && (isIdentChar(peek()) || peek() == '.')) lex += advance();

    size_t dots = 0;
    bool hasAlpha = false;
    for (char ch : lex) {
        if (ch == '.') ++dots;
        else if (!isDigit(ch)) hasAlpha = true;
    }

    if (!hasAlpha && dots == 0) {
        // Integer literal: 32-bit signed range.
        if (lex.size() > 10 || std::stoll(lex) > 2147483647LL) {
            error(line, "integer literal '" + lex + "' is out of range (maximum is 2147483647)");
        }
        addToken(TokenType::IntLiteral, lex, line, col);
        return;
    }
    if (!hasAlpha && dots == 1 && lex.front() != '.' && lex.back() != '.') {
        addToken(TokenType::FloatLiteral, lex, line, col);
        return;
    }

    // Recovery: keep a token of the most likely intended kind in the stream
    // so the parser does not report a follow-on error for the same mistake.
    if (hasAlpha && dots == 0) {
        error(line, "invalid token '" + lex + "': identifiers cannot start with a digit");
        addToken(TokenType::Identifier, lex, line, col);
        return;
    }
    error(line, "malformed number '" + lex + "'");
    addToken(dots ? TokenType::FloatLiteral : TokenType::IntLiteral, lex, line, col);
}

void Lexer::scanIdentifier() {
    int line = line_, col = col_;
    std::string lex;
    while (!atEnd() && isIdentChar(peek())) lex += advance();

    if (keywords().count(lex)) {
        addToken(TokenType::Keyword, lex, line, col);
        return;
    }
    if (lex.size() > kMaxIdentifierLength) {
        error(line, "identifier '" + lex + "' is longer than " +
                        std::to_string(kMaxIdentifierLength) + " characters");
    }
    addToken(TokenType::Identifier, lex, line, col);
}

// Character literal: exactly one character or one escape between quotes.
void Lexer::scanCharLiteral() {
    int line = line_, col = col_;
    advance();  // opening '

    if (atEnd() || peek() == '\n') {
        error(line, "unterminated character literal");
        return;
    }
    if (peek() == '\'') {
        advance();
        error(line, "empty character literal ''");
        addToken(TokenType::CharLiteral, "' '", line, col);
        return;
    }

    std::string body;
    if (peek() == '\\') {
        body += advance();
        char e = atEnd() ? '\0' : peek();
        if (e == 'n' || e == 't' || e == 'r' || e == '0' || e == '\\' || e == '\'' || e == '"') {
            body += advance();
        } else {
            if (!atEnd() && e != '\n') body += advance();
            error(line, "invalid escape sequence '" + body + "' in character literal");
        }
    } else {
        body += advance();
    }

    if (peek() == '\'') {
        advance();
        addToken(TokenType::CharLiteral, "'" + body + "'", line, col);
        return;
    }

    // Too many characters, or no closing quote on this line.
    while (!atEnd() && peek() != '\'' && peek() != '\n') body += advance();
    if (peek() == '\'') {
        advance();
        error(line, "character literal '" + body + "' must contain exactly one character");
    } else {
        error(line, "unterminated character literal '" + body);
    }
    addToken(TokenType::CharLiteral, "'?'", line, col);
}

void Lexer::scanStringLiteral() {
    int line = line_;
    std::string lex;
    lex += advance();
    while (!atEnd() && peek() != '"' && peek() != '\n') lex += advance();
    if (peek() == '"') lex += advance();
    error(line, "string literal " + lex + " is not supported (SmartLang has no string type)");
}

void Lexer::scanOperatorOrDelimiter() {
    int line = line_, col = col_;
    char c = peek();
    char n = peek(1);

    static const char* twoChar[] = {"==", "!=", "<=", ">=", "&&", "||", "++", "--"};
    for (const char* op : twoChar) {
        if (c == op[0] && n == op[1]) {
            advance();
            advance();
            addToken(TokenType::Operator, op, line, col);
            return;
        }
    }

    switch (c) {
        case '+': case '-': case '*': case '/': case '%':
        case '=': case '<': case '>': case '!':
            advance();
            addToken(TokenType::Operator, std::string(1, c), line, col);
            return;
        case '(': case ')': case '{': case '}': case ';': case ',':
            advance();
            addToken(TokenType::Delimiter, std::string(1, c), line, col);
            return;
        case '&':
            advance();
            error(line, "invalid token '&' (did you mean '&&'?)");
            return;
        case '|':
            advance();
            error(line, "invalid token '|' (did you mean '||'?)");
            return;
        default:
            advance();
            error(line, "invalid token '" + printable(c) + "'");
            return;
    }
}
