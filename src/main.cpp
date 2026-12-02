// main.cpp - command-line driver for the SmartLang compiler front-end.
//
// Usage: smartlang <source-file> [-o <output-dir>] [--quiet]
//
// Prints every phase's output to the console and writes the same output to
// files in the output directory (default: "output"):
//   tokens.txt, parse_tree.txt, parse_tree.dot, symbol_table.txt,
//   errors.txt, tac.txt
// Exit code: 0 = compiled without errors, 1 = errors found, 2 = usage / IO error.
//
// --txt (or answering "y" when asked in a double-clicked run) also saves the
// whole console output as <output-dir>/<program>_full_output.txt.
//
// Started without a file (e.g. double-clicked), it asks for one. When it owns
// its console window (double-clicked, or a file dropped onto the .exe) it waits
// for Enter before exiting, so the window does not close before it can be read.
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

#include "Compiler.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

std::string banner(const std::string& title) {
    std::string line(72, '=');
    return line + "\n " + title + "\n" + line + "\n";
}

std::string tokensText(const CompileResult& r) {
    std::ostringstream o;
    const char* sep = "+------+------+-----+-------------+----------------+----------------------+\n";
    o << sep << "| #    | Line | Col | Category    | Token type     | Lexeme               |\n" << sep;
    int i = 0;
    for (const auto& t : r.tokens) {
        if (t.type == TokenType::EndOfFile) break;
        o << "| " << std::left << std::setw(5) << ++i << "| " << std::setw(5) << t.line << "| "
          << std::setw(4) << t.column << "| " << std::setw(12) << tokenCategory(t.type) << "| "
          << std::setw(15) << tokenTypeName(t.type) << "| " << std::setw(21) << t.lexeme << "|\n";
    }
    o << sep << "Total tokens: " << i << "\n";
    if (r.lexicalErrors.empty()) {
        o << "No lexical errors.\n";
    } else {
        o << "\nInvalid tokens:\n";
        for (const auto& d : r.lexicalErrors) o << "  " << d.str() << "\n";
    }
    return o.str();
}

std::string treeText(const CompileResult& r) {
    std::ostringstream o;
    printTree(r.tree.get(), o);
    if (r.syntaxErrors.empty()) {
        o << "\nNo syntax errors.\n";
    } else {
        o << "\nSyntax errors (the tree above is the part that was recovered):\n";
        for (const auto& d : r.syntaxErrors) o << "  " << d.str() << "\n";
    }
    return o.str();
}

std::string symbolsText(const CompileResult& r) {
    if (!r.symbols) return "Skipped: semantic analysis needs a program without lexical/syntax errors.\n";
    std::ostringstream o;
    r.symbols->print(o);
    return o.str();
}

std::string errorsText(const CompileResult& r) {
    std::ostringstream o;
    auto all = r.allDiagnostics();
    if (all.empty()) {
        o << "No errors or warnings.\n";
    } else {
        for (const auto& d : all) o << d.str() << "\n";
    }
    int warnings = static_cast<int>(all.size()) - r.errorCount();
    o << "\n" << r.errorCount() << " error(s), " << warnings << " warning(s)";
    if (!r.semanticRan) o << "  [semantic analysis skipped because of earlier errors]";
    o << "\n";
    return o.str();
}

std::string tacText(const CompileResult& r) {
    if (!r.tacGenerated) return "Skipped: intermediate code is generated only for error-free programs.\n";
    std::ostringstream o;
    o << "Three-address code:\n\n";
    TacGenerator::printCode(r.tac, o);
    o << "Quadruple representation:\n\n";
    TacGenerator::printQuadruples(r.tac, o);
    return o.str();
}

bool writeFile(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary);
    f << text;
    return static_cast<bool>(f);
}

/** True when no shell started us: our console window closes as soon as we exit. */
bool ownsConsoleWindow() {
#ifdef _WIN32
    DWORD ids[2];
    return GetConsoleProcessList(ids, 2) <= 1;
#else
    return false;
#endif
}

void waitForEnter() {
    std::cout << "\nPress Enter to exit..." << std::flush;
    std::string line;
    std::getline(std::cin, line);
}

/** Asks for the source file; a path pasted or dragged in may be quoted. */
std::string askForInput() {
    std::cout << "SmartLang compiler front-end\n\n";
    std::error_code ec;
    if (fs::is_directory("examples", ec)) {
        std::cout << "Example programs:\n";
        for (const auto& e : fs::directory_iterator("examples", ec))
            if (e.path().extension() == ".sl") std::cout << "  " << e.path().string() << "\n";
        std::cout << "\n";
    }
    std::cout << "Enter the path of a .sl source file (or drag the file here): " << std::flush;
    std::string line;
    std::getline(std::cin, line);
    line.erase(0, line.find_first_not_of(" \t\r\n"));
    line.erase(line.find_last_not_of(" \t\r\n") + 1);
    if (line.size() >= 2 && line.front() == '"' && line.back() == '"') line = line.substr(1, line.size() - 2);
    std::cout << "\n";
    return line;
}

int run(int argc, char** argv) {
    std::string input;
    fs::path outDir = "output";
    bool quiet = false;
    bool saveTxt = false;
    bool outGiven = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if ((a == "-o" || a == "--out") && i + 1 < argc)
            outDir = argv[++i], outGiven = true;
        else if (a == "--txt" || a == "-t")
            saveTxt = true;
        else if (a == "--quiet" || a == "-q")
            quiet = true;
        else if (a == "-h" || a == "--help") {
            std::cout << "Usage: smartlang <source-file> [-o <output-dir>] [--txt] [--quiet]\n"
                         "  --txt   also save the full console output as one text file\n";
            return 0;
        } else
            input = a;
    }
    // Interactive: double-clicked (asks for the file) or a file dropped on the .exe.
    const bool interactive = ownsConsoleWindow();
    if (input.empty() && interactive) input = askForInput();
    if (input.empty()) {
        std::cerr << "Usage: smartlang <source-file> [-o <output-dir>] [--txt] [--quiet]\n";
        return 2;
    }

    std::ifstream in(input, std::ios::binary);
    if (!in) {
        std::cerr << "error: cannot open '" << input << "'\n";
        return 2;
    }
    std::stringstream buf;
    buf << in.rdbuf();

    // Interactive runs keep each program's results apart: output/<program name>.
    if (interactive && !outGiven) outDir = fs::path("output") / fs::path(input).stem();

    CompileResult r = compileSource(buf.str());

    std::string tokens = tokensText(r), tree = treeText(r), symbols = symbolsText(r),
                errors = errorsText(r), tac = tacText(r);

    const std::string full = banner("SmartLang compiler front-end  -  " + input) + "\n" +
                             banner("1. TOKENS (lexical analysis)") + tokens + "\n" +
                             banner("2. PARSE TREE (syntax analysis)") + tree + "\n" +
                             banner("3. SYMBOL TABLES (scoped)") + symbols + "\n" +
                             banner("4. ERRORS AND WARNINGS") + errors + "\n" +
                             banner("5. INTERMEDIATE CODE (three-address code)") + tac + "\n";
    if (!quiet) {
        std::cout << full;
    } else {
        std::cout << errors;
    }

    std::error_code ec;
    fs::create_directories(outDir, ec);
    std::ostringstream dot;
    writeDot(r.tree.get(), dot);
    bool ok = writeFile(outDir / "tokens.txt", tokens) && writeFile(outDir / "parse_tree.txt", tree) &&
              writeFile(outDir / "parse_tree.dot", dot.str()) &&
              writeFile(outDir / "symbol_table.txt", symbols) && writeFile(outDir / "errors.txt", errors) &&
              writeFile(outDir / "tac.txt", tac);
    if (!ok) {
        std::cerr << "error: could not write output files to '" << outDir.string() << "'\n";
        return 2;
    }
    std::cout << "Output files written to: " << outDir.string() << "\n";

    if (interactive && !saveTxt) {
        std::cout << "\nAlso save everything shown above as one text file? (y/n): " << std::flush;
        std::string answer;
        std::getline(std::cin, answer);
        saveTxt = !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
    }
    if (saveTxt) {
        const fs::path txt = outDir / (fs::path(input).stem().string() + "_full_output.txt");
        if (writeFile(txt, full))
            std::cout << "Saved: " << txt.string() << "\n";
        else
            std::cerr << "error: could not write '" << txt.string() << "'\n";
    }
    return r.errorCount() == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    int code = run(argc, argv);
    if (ownsConsoleWindow()) waitForEnter();
    return code;
}
