// TacGenerator.cpp - syntax-directed translation of the tree into TAC.
//
// Instruction forms (op field of the quadruple -> printed form):
//   func_begin f, n        -> func_begin f, n       (n = number of parameters)
//   func_end f             -> func_end f
//   =        a      x      -> x = a
//   + - * / % < <= > >= == != a b t  -> t = a op b
//   uminus   a      t      -> t = - a
//   not      a      t      -> t = ! a
//   cast     a T    t      -> t = (T) a
//   label           L      -> L:
//   goto            L      -> goto L
//   ifFalse  a      L      -> ifFalse a goto L
//   if       a      L      -> if a goto L
//   param    a             -> param a
//   call     f n    t      -> t = call f, n   (or "call f, n" without result)
//   return   a             -> return a
//
// && and || are short-circuit: the right operand is only evaluated when it
// can change the result.
#include "TacGenerator.h"

#include <iomanip>
#include <map>

#include <functional>

// Temporaries and labels skip any name the program itself uses, so a user
// variable called "t1" can never be confused with a compiler temporary.
std::string TacGenerator::newTemp() {
    std::string t;
    do t = "t" + std::to_string(++tempCount_);
    while (userNames_.count(t));
    temps_.insert(t);
    return t;
}

std::string TacGenerator::newLabel() {
    std::string l;
    do l = "L" + std::to_string(++labelCount_);
    while (userNames_.count(l));
    return l;
}

void TacGenerator::emit(const std::string& op, const std::string& a1, const std::string& a2,
                        const std::string& res) {
    code_.push_back(Quad{op, a1, a2, res});
}

std::vector<Quad> TacGenerator::generate(const Node* program) {
    code_.clear();
    temps_.clear();
    userNames_.clear();
    tempCount_ = labelCount_ = 0;
    std::function<void(const Node*)> collect = [&](const Node* n) {
        if (!n->value.empty()) userNames_.insert(n->value);
        for (const auto& ch : n->children) collect(ch.get());
    };
    collect(program);
    // Global initializers run first, then the functions.
    for (const auto& c : program->children)
        if (c->kind == NodeKind::VarDecl) genVarDecl(c.get());
    for (const auto& c : program->children)
        if (c->kind == NodeKind::FunctionDecl) genFunction(c.get());
    renumberTemps();
    return code_;
}

// Copy elimination (see assign) leaves gaps in the temporary numbers;
// renumber them t1, t2, ... in order of first appearance.
void TacGenerator::renumberTemps() {
    std::map<std::string, std::string> rename;
    int next = 0;
    auto fix = [&](std::string& name) {
        if (!temps_.count(name)) return;
        auto it = rename.find(name);
        if (it == rename.end()) {
            std::string t;
            do t = "t" + std::to_string(++next);
            while (userNames_.count(t));
            it = rename.emplace(name, t).first;
        }
        name = it->second;
    };
    for (auto& q : code_) {
        if (q.op == "func_begin" || q.op == "func_end" || q.op == "call") {
            fix(q.result);
            continue;
        }
        fix(q.arg1);
        fix(q.arg2);
        fix(q.result);
    }
}

void TacGenerator::genFunction(const Node* fn) {
    emit("func_begin", fn->value, std::to_string(fn->child(0)->children.size()));
    genBlock(fn->child(1));
    emit("func_end", fn->value);
}

void TacGenerator::genBlock(const Node* block) {
    for (const auto& s : block->children) genStatement(s.get());
}

// Stores an expression into a named variable. When the expression's value
// was just computed into a fresh temporary, that temporary is replaced by
// the variable (x = a + b instead of t1 = a + b; x = t1).
void TacGenerator::genStore(const std::string& target, const Node* expr) {
    assign(target, genExprConverted(expr));
}

void TacGenerator::assign(const std::string& target, const std::string& value) {
    if (temps_.count(value) && !code_.empty() && code_.back().result == value &&
        code_.back().op != "label") {
        code_.back().result = target;
        return;
    }
    emit("=", value, "", target);
}

void TacGenerator::genVarDecl(const Node* decl) {
    for (const auto& d : decl->children)
        if (const Node* init = d->child(0)) genStore(d->value, init);
}

void TacGenerator::genStatement(const Node* s) {
    switch (s->kind) {
        case NodeKind::VarDecl:
            genVarDecl(s);
            break;
        case NodeKind::Assign:
            genStore(s->value, s->child(0));
            break;
        case NodeKind::IncDec:
            emit(s->op == "++" ? "+" : "-", s->value, "1", s->value);
            break;
        case NodeKind::CallStmt:
            genCall(s->child(0), false);
            break;
        case NodeKind::Block:
            genBlock(s);
            break;
        case NodeKind::Return:
            emit("return", s->child(0) ? genExprConverted(s->child(0)) : "");
            break;
        case NodeKind::If: {
            // ifFalse c goto Lelse; then; goto Lend; Lelse: else; Lend:
            std::string cond = genExpr(s->child(0));
            std::string lElse = newLabel();
            emit("ifFalse", cond, "", lElse);
            genBlock(s->child(1));
            if (const Node* e = s->child(2)) {
                std::string lEnd = newLabel();
                // No jump is needed when the then-branch already returned.
                if (code_.empty() || code_.back().op != "return") emit("goto", "", "", lEnd);
                emit("label", "", "", lElse);
                if (e->kind == NodeKind::If)
                    genStatement(e);
                else
                    genBlock(e);
                emit("label", "", "", lEnd);
            } else {
                emit("label", "", "", lElse);
            }
            break;
        }
        case NodeKind::While: {
            // Lstart: c; ifFalse c goto Lend; body; goto Lstart; Lend:
            std::string lStart = newLabel(), lEnd = newLabel();
            emit("label", "", "", lStart);
            std::string cond = genExpr(s->child(0));
            emit("ifFalse", cond, "", lEnd);
            genBlock(s->child(1));
            emit("goto", "", "", lStart);
            emit("label", "", "", lEnd);
            break;
        }
        case NodeKind::For: {
            // init; Lstart: c; ifFalse c goto Lend; body; update; goto Lstart; Lend:
            if (s->child(0)->kind != NodeKind::Empty) genStatement(s->child(0));
            std::string lStart = newLabel(), lEnd = newLabel();
            emit("label", "", "", lStart);
            std::string cond = genExpr(s->child(1));
            emit("ifFalse", cond, "", lEnd);
            genBlock(s->child(3));
            if (s->child(2)->kind != NodeKind::Empty) genStatement(s->child(2));
            emit("goto", "", "", lStart);
            emit("label", "", "", lEnd);
            break;
        }
        default:
            break;
    }
}

std::string TacGenerator::genExprConverted(const Node* e) {
    std::string addr = genExpr(e);
    if (!e->convertTo.empty() && e->convertTo != e->type) {
        std::string t = newTemp();
        emit("cast", addr, e->convertTo, t);
        return t;
    }
    return addr;
}

std::string TacGenerator::genExpr(const Node* e) {
    switch (e->kind) {
        case NodeKind::IntLit:
        case NodeKind::FloatLit:
        case NodeKind::CharLit:
        case NodeKind::BoolLit:
        case NodeKind::Identifier:
            return e->value;
        case NodeKind::Call:
            return genCall(e, true);
        case NodeKind::Cast: {
            std::string a = genExprConverted(e->child(0));
            if (e->child(0)->type == e->declType) return a;  // no-op cast
            std::string t = newTemp();
            emit("cast", a, e->declType, t);
            return t;
        }
        case NodeKind::Unary: {
            std::string a = genExprConverted(e->child(0));
            std::string t = newTemp();
            emit(e->op == "-" ? "uminus" : "not", a, "", t);
            return t;
        }
        case NodeKind::Binary: {
            if (e->op == "&&" || e->op == "||") {
                // t = left; (ifFalse|if) t goto Lend; t = right; Lend:
                std::string t = newTemp();
                std::string lEnd = newLabel();
                assign(t, genExpr(e->child(0)));
                emit(e->op == "&&" ? "ifFalse" : "if", t, "", lEnd);
                assign(t, genExpr(e->child(1)));
                emit("label", "", "", lEnd);
                return t;
            }
            std::string a = genExprConverted(e->child(0));
            std::string b = genExprConverted(e->child(1));
            std::string t = newTemp();
            emit(e->op, a, b, t);
            return t;
        }
        default:
            return "";
    }
}

std::string TacGenerator::genCall(const Node* call, bool wantResult) {
    // Evaluate every argument first, then pass them, so nested calls do not
    // interleave their param instructions.
    std::vector<std::string> args;
    for (const auto& a : call->children) args.push_back(genExprConverted(a.get()));
    for (const auto& a : args) emit("param", a);
    std::string t = wantResult ? newTemp() : "";
    emit("call", call->value, std::to_string(args.size()), t);
    return t;
}

// ------------------------------------------------------------------ output

std::string TacGenerator::format(const Quad& q) {
    const std::string& op = q.op;
    if (op == "func_begin") return "func_begin " + q.arg1 + ", " + q.arg2;
    if (op == "func_end") return "func_end " + q.arg1;
    if (op == "label") return q.result + ":";
    if (op == "goto") return "goto " + q.result;
    if (op == "ifFalse") return "ifFalse " + q.arg1 + " goto " + q.result;
    if (op == "if") return "if " + q.arg1 + " goto " + q.result;
    if (op == "param") return "param " + q.arg1;
    if (op == "return") return q.arg1.empty() ? "return" : "return " + q.arg1;
    if (op == "call")
        return (q.result.empty() ? "" : q.result + " = ") + "call " + q.arg1 + ", " + q.arg2;
    if (op == "=") return q.result + " = " + q.arg1;
    if (op == "uminus") return q.result + " = - " + q.arg1;
    if (op == "not") return q.result + " = ! " + q.arg1;
    if (op == "cast") return q.result + " = (" + q.arg2 + ") " + q.arg1;
    return q.result + " = " + q.arg1 + " " + op + " " + q.arg2;
}

void TacGenerator::printCode(const std::vector<Quad>& code, std::ostream& out) {
    for (size_t i = 0; i < code.size(); ++i) {
        const Quad& q = code[i];
        bool flush = q.op == "label" || q.op == "func_begin" || q.op == "func_end";
        out << std::right << std::setw(4) << i << ":  " << (flush ? "" : "    ") << format(q) << "\n";
        if (q.op == "func_end") out << "\n";
    }
}

void TacGenerator::printQuadruples(const std::vector<Quad>& code, std::ostream& out) {
    const char* sep = "+------+------------+------------+------------+------------+\n";
    out << sep << "| #    | op         | arg1       | arg2       | result     |\n" << sep;
    for (size_t i = 0; i < code.size(); ++i) {
        const Quad& q = code[i];
        out << "| " << std::left << std::setw(5) << i << "| " << std::setw(11) << q.op << "| "
            << std::setw(11) << q.arg1 << "| " << std::setw(11) << q.arg2 << "| " << std::setw(11)
            << q.result << "|\n";
    }
    out << sep;
}
