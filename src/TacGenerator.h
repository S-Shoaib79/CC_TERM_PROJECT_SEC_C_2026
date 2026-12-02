// TacGenerator.h - intermediate code (three-address code) as quadruples.
#pragma once

#include <ostream>
#include <set>
#include <string>
#include <vector>

#include "ParseTree.h"

// One three-address instruction: result = arg1 op arg2.
struct Quad {
    std::string op;
    std::string arg1;
    std::string arg2;
    std::string result;
};

class TacGenerator {
public:
    // The tree must have passed semantic analysis (it relies on Node::type
    // and Node::convertTo).
    std::vector<Quad> generate(const Node* program);

    static std::string format(const Quad& q);
    static void printCode(const std::vector<Quad>& code, std::ostream& out);
    static void printQuadruples(const std::vector<Quad>& code, std::ostream& out);

private:
    std::vector<Quad> code_;
    int tempCount_ = 0;
    int labelCount_ = 0;
    std::set<std::string> userNames_;  // identifiers in the program: temps/labels avoid them
    std::set<std::string> temps_;      // every temporary created so far

    std::string newTemp();
    std::string newLabel();
    void emit(const std::string& op, const std::string& a1 = "", const std::string& a2 = "",
              const std::string& res = "");

    void genFunction(const Node* fn);
    void genBlock(const Node* block);
    void genStatement(const Node* s);
    void genStore(const std::string& target, const Node* expr);
    void assign(const std::string& target, const std::string& value);
    void renumberTemps();
    void genVarDecl(const Node* decl);

    std::string genExpr(const Node* e);         // address holding e's value
    std::string genExprConverted(const Node* e); // same, after any implicit widening
    std::string genCall(const Node* call, bool wantResult);
};
