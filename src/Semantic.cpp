// Semantic.cpp - semantic analysis over the parse tree.
//
// Pass 1 enters every function signature into the global scope, so functions
// may be called before their definition (and recursively).
// Pass 2 walks the tree in source order. It opens a new scope for every
// function, block, if/else branch, loop body and for-header, declares
// variables as they appear, resolves every identifier through the scope
// chain, and computes the type of every expression.
//
// Type rules (int may widen to float implicitly; everything else needs a cast):
//   + - * /        int|float operands         -> int, or float if either is float
//   %              int, int                   -> int
//   < <= > >=      numeric, numeric | char, char -> bool
//   == !=          numeric, numeric | same type  -> bool
//   && || !        bool operands              -> bool
//   unary -        int|float                  -> same type
//   (T) e          between int, float, char (bool only to bool)
#include "Semantic.h"

namespace {

bool isNumeric(const std::string& t) { return t == "int" || t == "float"; }

bool isZeroLiteral(const Node* n) {
    if (n->kind == NodeKind::IntLit) return n->value == "0";
    if (n->kind == NodeKind::FloatLit) {
        for (char c : n->value)
            if (c != '0' && c != '.') return false;
        return true;
    }
    return false;
}

// Widens the int side of a mixed int/float pair. Returns the common type.
std::string unifyNumeric(Node* left, const std::string& l, Node* right, const std::string& r) {
    if (l == r) return l;
    if (l == "int") left->convertTo = "float";
    if (r == "int") right->convertTo = "float";
    return "float";
}

}  // namespace

void SemanticAnalyzer::error(int line, const std::string& msg) {
    diags_.push_back(Diagnostic{"Semantic", line, msg, Severity::Error});
}

void SemanticAnalyzer::warning(int line, const std::string& msg) {
    diags_.push_back(Diagnostic{"Semantic", line, msg, Severity::Warning});
}

bool SemanticAnalyzer::assignable(const std::string& target, const std::string& src, Node* expr) {
    if (src == "error" || target == "error" || src == target) return true;
    if (target == "float" && src == "int") {
        expr->convertTo = "float";
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- program

void SemanticAnalyzer::analyze(Node* program) {
    declareFunctions(program);
    for (auto& child : program->children) {
        if (child->kind == NodeKind::VarDecl)
            visitVarDecl(child.get(), true);
        else if (child->kind == NodeKind::FunctionDecl)
            visitFunction(child.get());
    }
}

void SemanticAnalyzer::declareFunctions(Node* program) {
    for (auto& child : program->children) {
        if (child->kind != NodeKind::FunctionDecl) continue;
        Symbol fn;
        fn.name = child->value;
        fn.kind = "function";
        fn.type = child->declType;
        fn.line = child->line;
        fn.initialized = true;
        for (auto& p : child->child(0)->children) fn.paramTypes.push_back(p->declType);
        if (Symbol* existing = table_.declare(fn)) {
            error(child->line, "redefinition of function '" + fn.name + "' (first defined on line " +
                                   std::to_string(existing->line) + ")");
        }
    }
}

void SemanticAnalyzer::visitFunction(Node* fn) {
    currentFn_ = table_.global()->find(fn->value);
    table_.enterScope("function " + fn->value);

    for (auto& p : fn->child(0)->children) {
        Symbol param;
        param.name = p->value;
        param.kind = "parameter";
        param.type = p->declType;
        param.line = p->line;
        param.initialized = true;
        param.used = true;  // unused parameters are not reported
        if (table_.declare(param))
            error(p->line, "duplicate parameter '" + p->value + "' in function '" + fn->value + "'");
    }

    // Parameters and the outermost body declarations share one scope, so a
    // local that redeclares a parameter is reported as a redeclaration.
    Node* body = fn->child(1);
    visitStatements(body);

    if (!endsWithReturn(body)) {
        error(fn->line, "function '" + fn->value + "' must end with a return statement (return type '" +
                            fn->declType + "')");
    }
    closeScope();
    currentFn_ = nullptr;
}

bool SemanticAnalyzer::endsWithReturn(const Node* block) {
    if (!block || block->children.empty()) return false;
    const Node* last = block->children.back().get();
    switch (last->kind) {
        case NodeKind::Return: return true;
        case NodeKind::Block:  return endsWithReturn(last);
        case NodeKind::If:     return ifAlwaysReturns(last);
        default:               return false;
    }
}

bool SemanticAnalyzer::ifAlwaysReturns(const Node* ifNode) {
    const Node* elsePart = ifNode->child(2);
    if (!elsePart) return false;
    bool elseReturns = elsePart->kind == NodeKind::If ? ifAlwaysReturns(elsePart) : endsWithReturn(elsePart);
    return endsWithReturn(ifNode->child(1)) && elseReturns;
}

// ------------------------------------------------------------- statements

void SemanticAnalyzer::visitStatements(Node* block) {
    for (auto& s : block->children) visitStatement(s.get());
}

void SemanticAnalyzer::visitScopedBlock(Node* block, const std::string& scopeName) {
    table_.enterScope(scopeName + " (line " + std::to_string(block->line) + ")");
    visitStatements(block);
    closeScope();
}

void SemanticAnalyzer::closeScope() {
    for (const auto& sym : table_.current()->symbols) {
        if ((sym.kind == "variable" || sym.kind == "constant") && !sym.used)
            warning(sym.line, sym.kind + " '" + sym.name + "' is declared but never used");
    }
    table_.exitScope();
}

void SemanticAnalyzer::visitStatement(Node* s) {
    switch (s->kind) {
        case NodeKind::VarDecl:
            visitVarDecl(s, false);
            break;
        case NodeKind::Assign:
            visitAssign(s);
            break;
        case NodeKind::IncDec:
            visitIncDec(s);
            break;
        case NodeKind::CallStmt:
            visitExpr(s->child(0));
            break;
        case NodeKind::Block:
            visitScopedBlock(s, "block");
            break;
        case NodeKind::If: {
            visitCondition(s->child(0), "if");
            visitScopedBlock(s->child(1), "if-block");
            if (Node* e = s->child(2)) {
                if (e->kind == NodeKind::If)
                    visitStatement(e);  // else-if chain
                else
                    visitScopedBlock(e, "else-block");
            }
            break;
        }
        case NodeKind::While:
            visitCondition(s->child(0), "while");
            visitScopedBlock(s->child(1), "while-body");
            break;
        case NodeKind::For: {
            // The for-header gets its own scope so the loop variable is not
            // visible after the loop.
            table_.enterScope("for-header (line " + std::to_string(s->line) + ")");
            Node* init = s->child(0);
            if (init->kind == NodeKind::VarDecl)
                visitVarDecl(init, false);
            else if (init->kind != NodeKind::Empty)
                visitStatement(init);
            visitCondition(s->child(1), "for");
            if (s->child(2)->kind != NodeKind::Empty) visitStatement(s->child(2));
            visitScopedBlock(s->child(3), "for-body");
            closeScope();
            break;
        }
        case NodeKind::Return: {
            if (!currentFn_) break;
            Node* e = s->child(0);
            if (!e) {
                error(s->line, "return statement in function '" + currentFn_->name +
                                   "' must return a value of type '" + currentFn_->type + "'");
                break;
            }
            std::string t = visitExpr(e);
            if (!assignable(currentFn_->type, t, e)) {
                std::string msg = "function '" + currentFn_->name + "' must return '" + currentFn_->type +
                                  "' but the returned expression has type '" + t + "'";
                if (currentFn_->type == "int" && t == "float") msg += " (an explicit (int) cast is required)";
                error(s->line, msg);
            }
            break;
        }
        default:
            break;
    }
}

void SemanticAnalyzer::visitCondition(Node* cond, const std::string& keyword) {
    std::string t = visitExpr(cond);
    if (t != "bool" && t != "error")
        error(cond->line, "condition of '" + keyword + "' must be of type bool, but has type '" + t + "'");
}

void SemanticAnalyzer::visitVarDecl(Node* decl, bool global) {
    for (auto& d : decl->children) {
        Node* init = d->child(0);
        // The initializer is checked before the name is declared, so
        // "int x = x;" reports x as undeclared.
        std::string initType = init ? visitExpr(init) : "";

        Symbol sym;
        sym.name = d->value;
        sym.kind = decl->isConst ? "constant" : "variable";
        sym.type = decl->declType;
        sym.line = d->line;
        sym.initialized = init != nullptr || global;  // globals start at zero
        if (global) sym.used = true;                  // unused globals are not reported

        if (decl->isConst && !init)
            error(d->line, "constant '" + sym.name + "' must be initialized when it is declared");

        if (init && !assignable(sym.type, initType, init)) {
            if (sym.type == "int" && initType == "float")
                error(d->line, "cannot initialize 'int' variable '" + sym.name +
                                   "' with a 'float' value without an explicit cast");
            else
                error(d->line, "type mismatch: cannot initialize '" + sym.type + "' variable '" +
                                   sym.name + "' with a value of type '" + initType + "'");
        }

        if (Symbol* existing = table_.declare(sym)) {
            error(d->line, "redeclaration of '" + sym.name + "' in the same scope (already declared as a " +
                               existing->kind + " on line " + std::to_string(existing->line) + ")");
        }
    }
}

void SemanticAnalyzer::visitAssign(Node* s) {
    std::string valueType = visitExpr(s->child(0));
    Symbol* sym = table_.lookup(s->value);
    if (!sym) {
        error(s->line, "assignment to undeclared variable '" + s->value + "'");
        return;
    }
    if (sym->kind == "function") {
        error(s->line, "cannot assign to function '" + s->value + "'");
        return;
    }
    if (sym->kind == "constant") {
        error(s->line, "cannot assign to constant '" + s->value + "'");
        return;
    }
    if (!assignable(sym->type, valueType, s->child(0))) {
        if (sym->type == "int" && valueType == "float")
            error(s->line, "cannot assign a 'float' value to 'int' variable '" + s->value +
                               "' without an explicit cast");
        else
            error(s->line, "type mismatch: cannot assign a value of type '" + valueType + "' to '" +
                               sym->type + "' variable '" + s->value + "'");
    }
    sym->initialized = true;
}

void SemanticAnalyzer::visitIncDec(Node* s) {
    Symbol* sym = table_.lookup(s->value);
    if (!sym) {
        error(s->line, "undeclared identifier '" + s->value + "'");
        return;
    }
    if (sym->kind == "function") {
        error(s->line, "operator '" + s->op + "' cannot be applied to function '" + s->value + "'");
        return;
    }
    if (sym->kind == "constant") {
        error(s->line, "cannot modify constant '" + s->value + "'");
        return;
    }
    if (!isNumeric(sym->type))
        error(s->line, "operator '" + s->op + "' requires an int or float variable, but '" + s->value +
                           "' is '" + sym->type + "'");
    if (!sym->initialized && !sym->warnedUninitialized) {
        warning(s->line, "variable '" + s->value + "' may be used before it is initialized");
        sym->warnedUninitialized = true;
    }
    sym->used = true;
}

// ------------------------------------------------------------ expressions

std::string SemanticAnalyzer::visitExpr(Node* e) {
    std::string t;
    switch (e->kind) {
        case NodeKind::IntLit:     t = "int"; break;
        case NodeKind::FloatLit:   t = "float"; break;
        case NodeKind::CharLit:    t = "char"; break;
        case NodeKind::BoolLit:    t = "bool"; break;
        case NodeKind::Identifier: t = visitIdentifier(e); break;
        case NodeKind::Binary:     t = visitBinary(e); break;
        case NodeKind::Unary:      t = visitUnary(e); break;
        case NodeKind::Cast:       t = visitCast(e); break;
        case NodeKind::Call:       t = visitCall(e); break;
        default:                   t = "error"; break;
    }
    e->type = t;
    return t;
}

std::string SemanticAnalyzer::visitIdentifier(Node* e) {
    Symbol* sym = table_.lookup(e->value);
    if (!sym) {
        error(e->line, "undeclared identifier '" + e->value + "'");
        return "error";
    }
    if (sym->kind == "function") {
        error(e->line, "function '" + e->value + "' is used as a value (missing argument list '()')");
        return "error";
    }
    sym->used = true;
    if (!sym->initialized && !sym->warnedUninitialized) {
        warning(e->line, "variable '" + e->value + "' may be used before it is initialized");
        sym->warnedUninitialized = true;
    }
    return sym->type;
}

std::string SemanticAnalyzer::visitBinary(Node* e) {
    Node* L = e->child(0);
    Node* R = e->child(1);
    std::string l = visitExpr(L);
    std::string r = visitExpr(R);
    if (l == "error" || r == "error") return "error";
    const std::string& op = e->op;
    std::string operands = "'" + l + "' and '" + r + "'";

    if (op == "+" || op == "-" || op == "*" || op == "/") {
        if (op == "/" && isZeroLiteral(R)) warning(e->line, "division by zero");
        if (isNumeric(l) && isNumeric(r)) return unifyNumeric(L, l, R, r);
        error(e->line, "operator '" + op + "' cannot be applied to operands of type " + operands);
        return "error";
    }
    if (op == "%") {
        if (isZeroLiteral(R)) warning(e->line, "modulo by zero");
        if (l == "int" && r == "int") return "int";
        error(e->line, "operator '%' requires int operands, but got " + operands);
        return "error";
    }
    if (op == "<" || op == "<=" || op == ">" || op == ">=") {
        if (isNumeric(l) && isNumeric(r)) {
            unifyNumeric(L, l, R, r);
            return "bool";
        }
        if (l == "char" && r == "char") return "bool";
        error(e->line, "operator '" + op + "' cannot compare operands of type " + operands);
        return "error";
    }
    if (op == "==" || op == "!=") {
        if (isNumeric(l) && isNumeric(r)) {
            unifyNumeric(L, l, R, r);
            return "bool";
        }
        if (l == r) return "bool";
        error(e->line, "operator '" + op + "' cannot compare operands of type " + operands);
        return "error";
    }
    if (op == "&&" || op == "||") {
        if (l == "bool" && r == "bool") return "bool";
        error(e->line, "operator '" + op + "' requires bool operands, but got " + operands);
        return "error";
    }
    return "error";
}

std::string SemanticAnalyzer::visitUnary(Node* e) {
    std::string t = visitExpr(e->child(0));
    if (t == "error") return "error";
    if (e->op == "-") {
        if (isNumeric(t)) return t;
        error(e->line, "unary '-' cannot be applied to an operand of type '" + t + "'");
        return "error";
    }
    if (t == "bool") return "bool";  // '!'
    error(e->line, "operator '!' requires a bool operand, but got '" + t + "'");
    return "error";
}

std::string SemanticAnalyzer::visitCast(Node* e) {
    std::string t = visitExpr(e->child(0));
    if (t == "error") return "error";
    const std::string& target = e->declType;
    bool scalar = (t == "int" || t == "float" || t == "char") &&
                  (target == "int" || target == "float" || target == "char");
    if (!scalar && t != target) {
        error(e->line, "invalid cast from '" + t + "' to '" + target + "'");
        return "error";
    }
    return target;
}

std::string SemanticAnalyzer::visitCall(Node* e) {
    std::vector<std::string> argTypes;
    for (auto& a : e->children) argTypes.push_back(visitExpr(a.get()));

    Symbol* sym = table_.lookup(e->value);
    if (!sym) {
        error(e->line, "call to undeclared function '" + e->value + "'");
        return "error";
    }
    if (sym->kind != "function") {
        error(e->line, "'" + e->value + "' is a " + sym->kind + " of type '" + sym->type +
                           "', not a function");
        return "error";
    }
    sym->used = true;

    if (argTypes.size() != sym->paramTypes.size()) {
        error(e->line, "function '" + e->value + "' expects " + std::to_string(sym->paramTypes.size()) +
                           " argument(s) but " + std::to_string(argTypes.size()) + " were given");
        return sym->type;
    }
    for (size_t i = 0; i < argTypes.size(); ++i) {
        if (!assignable(sym->paramTypes[i], argTypes[i], e->child(i))) {
            error(e->line, "argument " + std::to_string(i + 1) + " of call to '" + e->value +
                               "': expected '" + sym->paramTypes[i] + "' but got '" + argTypes[i] + "'");
        }
    }
    return sym->type;
}
