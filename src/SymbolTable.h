// SymbolTable.h - scoped symbol table (a tree of scopes).
#pragma once

#include <deque>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

struct Symbol {
    std::string name;
    std::string kind;                     // "variable", "constant", "parameter", "function"
    std::string type;                     // value type, or return type for functions
    int line = 0;
    std::vector<std::string> paramTypes;  // functions only
    bool initialized = false;
    bool used = false;
    bool warnedUninitialized = false;
};

struct Scope {
    int id = 0;
    std::string name;      // "global", "function add", "block (line 7)", ...
    int level = 0;         // nesting depth; global = 0
    Scope* parent = nullptr;
    std::deque<Symbol> symbols;   // deque: pointers stay valid as symbols are added

    Symbol* find(const std::string& n);
};

class SymbolTable {
public:
    SymbolTable();

    Scope* global() const { return scopes_.front().get(); }
    Scope* current() const { return current_; }

    Scope* enterScope(const std::string& name);
    void exitScope();

    // Adds sym to the current scope. Returns nullptr on success, or the
    // existing symbol if the name is already declared in THIS scope.
    Symbol* declare(const Symbol& sym, Symbol** inserted = nullptr);

    // Innermost-to-outermost search (static scoping).
    Symbol* lookup(const std::string& name) const;

    const std::vector<std::unique_ptr<Scope>>& scopes() const { return scopes_; }

    void print(std::ostream& out) const;

private:
    std::vector<std::unique_ptr<Scope>> scopes_;  // every scope ever created, in order
    Scope* current_ = nullptr;
};
