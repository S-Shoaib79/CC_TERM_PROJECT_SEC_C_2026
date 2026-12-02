// SymbolTable.cpp
#include "SymbolTable.h"

#include <iomanip>
#include <sstream>

Symbol* Scope::find(const std::string& n) {
    for (auto& s : symbols)
        if (s.name == n) return &s;
    return nullptr;
}

SymbolTable::SymbolTable() {
    auto g = std::make_unique<Scope>();
    g->id = 0;
    g->name = "global";
    g->level = 0;
    current_ = g.get();
    scopes_.push_back(std::move(g));
}

Scope* SymbolTable::enterScope(const std::string& name) {
    auto s = std::make_unique<Scope>();
    s->id = static_cast<int>(scopes_.size());
    s->name = name;
    s->level = current_->level + 1;
    s->parent = current_;
    current_ = s.get();
    scopes_.push_back(std::move(s));
    return current_;
}

void SymbolTable::exitScope() {
    if (current_->parent) current_ = current_->parent;
}

Symbol* SymbolTable::declare(const Symbol& sym, Symbol** inserted) {
    if (Symbol* existing = current_->find(sym.name)) return existing;
    current_->symbols.push_back(sym);
    if (inserted) *inserted = &current_->symbols.back();
    return nullptr;
}

Symbol* SymbolTable::lookup(const std::string& name) const {
    for (Scope* s = current_; s; s = s->parent)
        if (Symbol* sym = s->find(name)) return sym;
    return nullptr;
}

void SymbolTable::print(std::ostream& out) const {
    const char* sep = "+----------------------+------------+--------+------+------------------------------+\n";
    for (const auto& sp : scopes_) {
        const Scope& s = *sp;
        out << "Scope #" << s.id << ": " << s.name << "  (level " << s.level;
        if (s.parent) out << ", parent: #" << s.parent->id << " " << s.parent->name;
        out << ")\n";
        if (s.symbols.empty()) {
            out << "  (no symbols)\n\n";
            continue;
        }
        out << sep;
        out << "| " << std::left << std::setw(21) << "Name" << "| " << std::setw(11) << "Kind"
            << "| " << std::setw(7) << "Type" << "| " << std::setw(5) << "Line" << "| "
            << std::setw(29) << "Details" << "|\n";
        out << sep;
        for (const auto& sym : s.symbols) {
            std::string details;
            if (sym.kind == "function") {
                std::ostringstream p;
                p << "params: (";
                for (size_t i = 0; i < sym.paramTypes.size(); ++i)
                    p << (i ? ", " : "") << sym.paramTypes[i];
                p << ")";
                details = p.str();
            } else {
                details = sym.initialized ? "initialized" : "not initialized";
                if (!sym.used) details += ", unused";
            }
            out << "| " << std::left << std::setw(21) << sym.name << "| " << std::setw(11)
                << sym.kind << "| " << std::setw(7) << sym.type << "| " << std::setw(5)
                << sym.line << "| " << std::setw(29) << details << "|\n";
        }
        out << sep << "\n";
    }
}
