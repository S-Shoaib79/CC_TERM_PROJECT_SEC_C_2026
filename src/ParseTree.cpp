// ParseTree.cpp - labels and printers for the parse tree.
#include "ParseTree.h"

#include <functional>

std::string nodeKindName(NodeKind k) {
    switch (k) {
        case NodeKind::Program:      return "Program";
        case NodeKind::FunctionDecl: return "FunctionDecl";
        case NodeKind::ParamList:    return "ParamList";
        case NodeKind::Param:        return "Param";
        case NodeKind::Block:        return "Block";
        case NodeKind::VarDecl:      return "VarDecl";
        case NodeKind::Declarator:   return "Declarator";
        case NodeKind::Assign:       return "Assign";
        case NodeKind::IncDec:       return "IncDec";
        case NodeKind::If:           return "If";
        case NodeKind::While:        return "While";
        case NodeKind::For:          return "For";
        case NodeKind::Return:       return "Return";
        case NodeKind::CallStmt:     return "CallStmt";
        case NodeKind::Empty:        return "Empty";
        case NodeKind::Binary:       return "BinaryExpr";
        case NodeKind::Unary:        return "UnaryExpr";
        case NodeKind::Cast:         return "Cast";
        case NodeKind::Call:         return "Call";
        case NodeKind::Identifier:   return "Identifier";
        case NodeKind::IntLit:       return "IntLiteral";
        case NodeKind::FloatLit:     return "FloatLiteral";
        case NodeKind::CharLit:      return "CharLiteral";
        case NodeKind::BoolLit:      return "BoolLiteral";
    }
    return "?";
}

std::string Node::label() const {
    std::string detail;
    switch (kind) {
        case NodeKind::FunctionDecl: detail = declType + " " + value; break;
        case NodeKind::Param:        detail = declType + " " + value; break;
        case NodeKind::VarDecl:      detail = (isConst ? "const " : "") + declType; break;
        case NodeKind::Declarator:
        case NodeKind::Assign:
        case NodeKind::Call:
        case NodeKind::Identifier:
        case NodeKind::IntLit:
        case NodeKind::FloatLit:
        case NodeKind::CharLit:
        case NodeKind::BoolLit:      detail = value; break;
        case NodeKind::IncDec:       detail = value + op; break;
        case NodeKind::Binary:
        case NodeKind::Unary:        detail = op; break;
        case NodeKind::Cast:         detail = "(" + declType + ")"; break;
        default: break;
    }
    std::string s = nodeKindName(kind);
    if (!detail.empty()) s += " [" + detail + "]";
    return s;
}

void printTree(const Node* node, std::ostream& out) {
    if (!node) return;
    std::function<void(const Node*, const std::string&, bool, bool)> rec =
        [&](const Node* n, const std::string& prefix, bool last, bool root) {
            out << prefix;
            if (!root) out << (last ? "`-- " : "|-- ");
            out << n->label();
            if (n->kind != NodeKind::Program) out << "  (line " << n->line << ")";
            out << "\n";
            std::string childPrefix = root ? "" : prefix + (last ? "    " : "|   ");
            for (size_t i = 0; i < n->children.size(); ++i)
                rec(n->children[i].get(), childPrefix, i + 1 == n->children.size(), false);
        };
    rec(node, "", true, true);
}

static std::string dotEscape(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        r += c;
    }
    return r;
}

void writeDot(const Node* node, std::ostream& out) {
    out << "digraph ParseTree {\n  node [shape=box, fontname=\"Times New Roman\"];\n";
    int counter = 0;
    std::function<int(const Node*)> rec = [&](const Node* n) {
        int id = counter++;
        out << "  n" << id << " [label=\"" << dotEscape(n->label()) << "\"];\n";
        for (const auto& c : n->children) {
            int cid = rec(c.get());
            out << "  n" << id << " -> n" << cid << ";\n";
        }
        return id;
    };
    if (node) rec(node);
    out << "}\n";
}
