// ParseTree.h - the tree built by the parser and annotated by the semantic analyzer.
#pragma once

#include <memory>
#include <ostream>
#include <string>
#include <vector>

enum class NodeKind {
    Program,
    FunctionDecl,   // value = name, declType = return type; children: ParamList, Block
    ParamList,      // children: Param*
    Param,          // value = name, declType = type
    Block,          // children: statements
    VarDecl,        // declType = type, isConst; children: Declarator+
    Declarator,     // value = name; optional child: initializer expression
    Assign,         // value = target name; child: expression
    IncDec,         // value = target name, op = "++" or "--"
    If,             // children: condition, then-Block, [else: Block or If]
    While,          // children: condition, Block
    For,            // children: init (VarDecl/Assign/IncDec/Empty), condition, update, Block
    Return,         // optional child: expression
    CallStmt,       // child: Call
    Empty,          // placeholder for an omitted for-loop part
    Binary,         // op; children: left, right
    Unary,          // op ("-" or "!"); child: operand
    Cast,           // declType = target type; child: operand
    Call,           // value = function name; children: arguments
    Identifier,     // value = name
    IntLit,
    FloatLit,
    CharLit,
    BoolLit         // value = lexeme
};

std::string nodeKindName(NodeKind k);

struct Node {
    NodeKind kind;
    int line = 0;
    std::string value;
    std::string op;
    std::string declType;
    bool isConst = false;
    std::vector<std::unique_ptr<Node>> children;

    // Filled in by the semantic analyzer.
    std::string type;        // type of an expression ("int", "float", "char", "bool", "error")
    std::string convertTo;   // implicit widening the TAC generator must emit (e.g. "float")

    Node(NodeKind k, int ln) : kind(k), line(ln) {}

    Node* add(std::unique_ptr<Node> child) {
        children.push_back(std::move(child));
        return children.back().get();
    }
    Node* child(size_t i) const { return i < children.size() ? children[i].get() : nullptr; }

    std::string label() const;
};

using NodePtr = std::unique_ptr<Node>;

inline NodePtr makeNode(NodeKind k, int line) { return std::make_unique<Node>(k, line); }

// ASCII tree, e.g.
// Program
// `-- FunctionDecl [int add]  (line 1)
void printTree(const Node* node, std::ostream& out);

// Graphviz DOT version of the same tree (render with `dot -Tpng`).
void writeDot(const Node* node, std::ostream& out);
