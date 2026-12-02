// Token.h - token kinds produced by the lexical analyzer.
#pragma once

#include <set>
#include <string>

enum class TokenType {
    Keyword,
    Identifier,
    IntLiteral,
    FloatLiteral,
    CharLiteral,
    Operator,
    Delimiter,
    EndOfFile
};

struct Token {
    TokenType type = TokenType::EndOfFile;
    std::string lexeme;
    int line = 0;
    int column = 0;
};

// The five token classes required by the specification.
inline std::string tokenCategory(TokenType t) {
    switch (t) {
        case TokenType::Keyword:      return "Keyword";
        case TokenType::Identifier:   return "Identifier";
        case TokenType::IntLiteral:
        case TokenType::FloatLiteral:
        case TokenType::CharLiteral:  return "Literal";
        case TokenType::Operator:     return "Operator";
        case TokenType::Delimiter:    return "Delimiter";
        case TokenType::EndOfFile:    return "EOF";
    }
    return "?";
}

// A more specific name, printed next to the category in the token table.
inline std::string tokenTypeName(TokenType t) {
    switch (t) {
        case TokenType::Keyword:      return "KEYWORD";
        case TokenType::Identifier:   return "IDENTIFIER";
        case TokenType::IntLiteral:   return "INT_LITERAL";
        case TokenType::FloatLiteral: return "FLOAT_LITERAL";
        case TokenType::CharLiteral:  return "CHAR_LITERAL";
        case TokenType::Operator:     return "OPERATOR";
        case TokenType::Delimiter:    return "DELIMITER";
        case TokenType::EndOfFile:    return "EOF";
    }
    return "?";
}

inline const std::set<std::string>& keywords() {
    static const std::set<std::string> k = {
        "int", "float", "char", "bool", "const", "if", "else",
        "for", "while", "return", "true", "false"};
    return k;
}

inline bool isTypeName(const std::string& s) {
    return s == "int" || s == "float" || s == "char" || s == "bool";
}
