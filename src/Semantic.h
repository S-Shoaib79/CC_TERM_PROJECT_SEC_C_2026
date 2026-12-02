// Semantic.h - scope rules, type checking and function validation.
#pragma once

#include <string>

#include "Diagnostics.h"
#include "ParseTree.h"
#include "SymbolTable.h"

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(SymbolTable& table) : table_(table) {}

    // Annotates every expression node with its type (Node::type) and marks
    // implicit int->float widenings (Node::convertTo) for the code generator.
    void analyze(Node* program);

    const DiagnosticList& diagnostics() const { return diags_; }

private:
    SymbolTable& table_;
    DiagnosticList diags_;
    const Symbol* currentFn_ = nullptr;

    void error(int line, const std::string& msg);
    void warning(int line, const std::string& msg);

    void declareFunctions(Node* program);
    void visitFunction(Node* fn);
    void visitStatements(Node* block);
    void visitScopedBlock(Node* block, const std::string& scopeName);
    void closeScope();
    void visitStatement(Node* stmt);
    void visitVarDecl(Node* decl, bool global);
    void visitAssign(Node* stmt);
    void visitIncDec(Node* stmt);
    void visitCondition(Node* cond, const std::string& keyword);

    std::string visitExpr(Node* e);
    std::string visitBinary(Node* e);
    std::string visitUnary(Node* e);
    std::string visitCast(Node* e);
    std::string visitIdentifier(Node* e);
    std::string visitCall(Node* e);

    // True when a value of type `src` may be stored in a `target` slot.
    // Records an implicit int->float widening on `expr` when needed.
    static bool assignable(const std::string& target, const std::string& src, Node* expr);
    static bool endsWithReturn(const Node* block);
    static bool ifAlwaysReturns(const Node* ifNode);
};
