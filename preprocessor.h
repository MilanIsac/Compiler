#ifndef PREPROCESSOR_H
#define PREPROCESSOR_H

#include <string>
#include <unordered_map>
#include <vector>

// ============================================================
// A small C preprocessor.
//
// Supported directives:
//
//     #include "file"      #include <file>
//     #define NAME value
//     #define NAME(a, b) expression
//     #undef NAME
//     #ifdef NAME         #ifndef NAME
//     #if expression      #elif expression
//     #else               #endif
//
// A handful of common standard headers are provided as built-in
// declarations so programs can include <stdio.h>, <stdlib.h>,
// <string.h>, <stddef.h>, <stdint.h> and <limits.h>.
// ============================================================

class Preprocessor
{
private:
    struct Macro
    {
        bool functionLike = false;
        std::vector<std::string> parameters;
        std::string body;
    };

    struct Conditional
    {
        bool parentActive = true;
        bool active = true;
        bool anyTaken = false;
        bool elseSeen = false;
    };

    std::unordered_map<std::string, Macro> macros;
    std::vector<Conditional> conditionals;
    std::vector<std::string> includeStack;

    std::string processText(
        const std::string& text,
        const std::string& filename);

    bool processInclude(
        const std::string& name,
        bool angled,
        const std::string& currentFile,
        std::string& output);

    void processDirective(
        const std::string& line,
        const std::string& filename,
        std::string& output);

    void defineMacro(const std::string& rest);

    std::string expandLine(const std::string& line, int depth = 0) const;

    bool evaluateCondition(const std::string& expression) const;

    bool isActive() const;

    bool isDefined(const std::string& name) const;

    std::string builtinHeader(const std::string& name) const;

    static std::string stripComments(const std::string& text);
    static std::string trim(const std::string& text);
    static std::string directoryOf(const std::string& path);

public:
    std::string preprocess(
        const std::string& source,
        const std::string& filename);
};

#endif
