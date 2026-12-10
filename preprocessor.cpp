#include "preprocessor.h"

#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>

// ============================================================
// Small helpers
// ============================================================

namespace
{

bool isIdentifierStart(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool isIdentifierChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::string readLine(
    std::istream& in)
{
    std::string line;
    std::getline(in, line);

    return line;
}

// ============================================================
// Tiny integer expression evaluator for #if / #elif
// ============================================================

struct ConditionParser
{
    const std::string& text;
    size_t pos = 0;

    explicit ConditionParser(const std::string& value)
        : text(value)
    {
    }

    void skip()
    {
        while (pos < text.size() &&
               std::isspace(static_cast<unsigned char>(text[pos])))
        {
            ++pos;
        }
    }

    bool match(const std::string& token)
    {
        skip();

        if (text.compare(pos, token.size(), token) == 0)
        {
            pos += token.size();
            return true;
        }

        return false;
    }

    long long parseOr()
    {
        long long value = parseAnd();

        while (match("||"))
        {
            long long right = parseAnd();
            value = (value != 0 || right != 0) ? 1 : 0;
        }

        return value;
    }

    long long parseAnd()
    {
        long long value = parseEquality();

        while (match("&&"))
        {
            long long right = parseEquality();
            value = (value != 0 && right != 0) ? 1 : 0;
        }

        return value;
    }

    long long parseEquality()
    {
        long long value = parseRelational();

        while (true)
        {
            if (match("=="))
                value = (value == parseRelational()) ? 1 : 0;
            else if (match("!="))
                value = (value != parseRelational()) ? 1 : 0;
            else
                break;
        }

        return value;
    }

    long long parseRelational()
    {
        long long value = parseAdditive();

        while (true)
        {
            if (match("<="))
                value = (value <= parseAdditive()) ? 1 : 0;
            else if (match(">="))
                value = (value >= parseAdditive()) ? 1 : 0;
            else if (match("<"))
                value = (value < parseAdditive()) ? 1 : 0;
            else if (match(">"))
                value = (value > parseAdditive()) ? 1 : 0;
            else
                break;
        }

        return value;
    }

    long long parseAdditive()
    {
        long long value = parseMultiplicative();

        while (true)
        {
            if (match("+"))
                value += parseMultiplicative();
            else if (match("-"))
                value -= parseMultiplicative();
            else
                break;
        }

        return value;
    }

    long long parseMultiplicative()
    {
        long long value = parseUnary();

        while (true)
        {
            if (match("*"))
                value *= parseUnary();
            else if (match("/"))
            {
                long long divisor = parseUnary();
                value = divisor == 0 ? 0 : value / divisor;
            }
            else if (match("%"))
            {
                long long divisor = parseUnary();
                value = divisor == 0 ? 0 : value % divisor;
            }
            else
                break;
        }

        return value;
    }

    long long parseUnary()
    {
        if (match("!"))
            return parseUnary() == 0 ? 1 : 0;

        if (match("-"))
            return -parseUnary();

        if (match("+"))
            return parseUnary();

        return parsePrimary();
    }

    long long parsePrimary()
    {
        skip();

        if (match("("))
        {
            long long value = parseOr();
            match(")");
            return value;
        }

        size_t start = pos;

        while (pos < text.size() &&
               std::isdigit(static_cast<unsigned char>(text[pos])))
        {
            ++pos;
        }

        if (pos == start)
        {
            // Skip an unexpected token so evaluation terminates.
            if (pos < text.size())
                ++pos;

            return 0;
        }

        try
        {
            return std::stoll(text.substr(start, pos - start));
        }
        catch (...)
        {
            return 0;
        }
    }
};

} // namespace

// ============================================================
// Trim
// ============================================================

std::string Preprocessor::trim(const std::string& text)
{
    size_t begin = 0;
    size_t end = text.size();

    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])))
    {
        ++begin;
    }

    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])))
    {
        --end;
    }

    return text.substr(begin, end - begin);
}

// ============================================================
// Directory part of a path
// ============================================================

std::string Preprocessor::directoryOf(const std::string& path)
{
    size_t slash = path.find_last_of("/\\");

    if (slash == std::string::npos)
        return "";

    return path.substr(0, slash);
}

// ============================================================
// Remove comments while preserving newlines and literals
// ============================================================

std::string Preprocessor::stripComments(const std::string& text)
{
    std::string result;
    result.reserve(text.size());

    enum class State
    {
        Normal,
        LineComment,
        BlockComment,
        StringLiteral,
        CharLiteral
    };

    State state = State::Normal;

    for (size_t i = 0; i < text.size(); ++i)
    {
        char c = text[i];
        char next = (i + 1 < text.size()) ? text[i + 1] : '\0';

        switch (state)
        {
            case State::Normal:
                if (c == '/' && next == '/')
                {
                    state = State::LineComment;
                    ++i;
                }
                else if (c == '/' && next == '*')
                {
                    state = State::BlockComment;
                    ++i;
                }
                else if (c == '"')
                {
                    state = State::StringLiteral;
                    result.push_back(c);
                }
                else if (c == '\'')
                {
                    state = State::CharLiteral;
                    result.push_back(c);
                }
                else
                {
                    result.push_back(c);
                }
                break;

            case State::LineComment:
                if (c == '\n')
                {
                    result.push_back(c);
                    state = State::Normal;
                }
                break;

            case State::BlockComment:
                if (c == '*' && next == '/')
                {
                    state = State::Normal;
                    ++i;
                }
                else if (c == '\n')
                {
                    result.push_back(c);
                }
                break;

            case State::StringLiteral:
                result.push_back(c);

                if (c == '\\' && i + 1 < text.size())
                {
                    result.push_back(text[++i]);
                }
                else if (c == '"')
                {
                    state = State::Normal;
                }
                break;

            case State::CharLiteral:
                result.push_back(c);

                if (c == '\\' && i + 1 < text.size())
                {
                    result.push_back(text[++i]);
                }
                else if (c == '\'')
                {
                    state = State::Normal;
                }
                break;
        }
    }

    return result;
}

// ============================================================
// Active conditional state
// ============================================================

bool Preprocessor::isActive() const
{
    if (conditionals.empty())
        return true;

    return conditionals.back().active;
}

bool Preprocessor::isDefined(const std::string& name) const
{
    return macros.find(name) != macros.end();
}

// ============================================================
// Macro definition
// ============================================================

void Preprocessor::defineMacro(const std::string& rest)
{
    size_t pos = 0;

    while (pos < rest.size() &&
           std::isspace(static_cast<unsigned char>(rest[pos])))
    {
        ++pos;
    }

    size_t nameStart = pos;

    while (pos < rest.size() && isIdentifierChar(rest[pos]))
    {
        ++pos;
    }

    if (pos == nameStart)
        return;

    std::string name = rest.substr(nameStart, pos - nameStart);

    Macro macro;

    // A '(' immediately after the name makes this a function-like
    // macro.  A space before '(' means object-like.
    if (pos < rest.size() && rest[pos] == '(')
    {
        macro.functionLike = true;

        ++pos;
        std::string current;
        int depth = 0;

        for (; pos < rest.size(); ++pos)
        {
            char c = rest[pos];

            if (c == '(')
            {
                ++depth;
                current.push_back(c);
            }
            else if (c == ')')
            {
                if (depth == 0)
                {
                    std::string parameter = trim(current);

                    if (!parameter.empty())
                        macro.parameters.push_back(parameter);

                    current.clear();
                    ++pos;
                    break;
                }

                --depth;
                current.push_back(c);
            }
            else if (c == ',' && depth == 0)
            {
                std::string parameter = trim(current);

                if (!parameter.empty())
                    macro.parameters.push_back(parameter);

                current.clear();
            }
            else
            {
                current.push_back(c);
            }
        }

        macro.body = trim(rest.substr(pos));
    }
    else
    {
        macro.body = trim(rest.substr(pos));
    }

    macros[name] = macro;
}

// ============================================================
// Macro expansion
// ============================================================

std::string Preprocessor::expandLine(
    const std::string& line,
    int depth) const
{
    if (depth > 64)
        return line;

    std::string result;
    size_t i = 0;

    while (i < line.size())
    {
        char c = line[i];

        // Copy string and character literals verbatim.
        if (c == '"' || c == '\'')
        {
            char quote = c;
            result.push_back(c);
            ++i;

            while (i < line.size())
            {
                char d = line[i];
                result.push_back(d);

                if (d == '\\' && i + 1 < line.size())
                {
                    result.push_back(line[++i]);
                    ++i;
                    continue;
                }

                ++i;

                if (d == quote)
                    break;
            }

            continue;
        }

        if (!isIdentifierStart(c))
        {
            result.push_back(c);
            ++i;
            continue;
        }

        size_t start = i;

        while (i < line.size() && isIdentifierChar(line[i]))
        {
            ++i;
        }

        std::string word = line.substr(start, i - start);

        auto it = macros.find(word);

        if (it == macros.end())
        {
            result += word;
            continue;
        }

        const Macro& macro = it->second;

        if (!macro.functionLike)
        {
            result += expandLine(macro.body, depth + 1);
            continue;
        }

        // Function-like macro: it must be followed by '('.
        size_t open = i;

        while (open < line.size() &&
               std::isspace(static_cast<unsigned char>(line[open])))
        {
            ++open;
        }

        if (open >= line.size() || line[open] != '(')
        {
            result += word;
            continue;
        }

        std::vector<std::string> arguments;
        std::string current;
        int parenDepth = 0;
        bool closed = false;
        size_t scan = open + 1;

        for (; scan < line.size(); ++scan)
        {
            char d = line[scan];

            if (d == '"' || d == '\'')
            {
                char quote = d;
                current.push_back(d);
                ++scan;

                while (scan < line.size())
                {
                    char e = line[scan];
                    current.push_back(e);

                    if (e == '\\' && scan + 1 < line.size())
                    {
                        current.push_back(line[++scan]);
                        ++scan;
                        continue;
                    }

                    ++scan;

                    if (e == quote)
                        break;
                }

                --scan;
                continue;
            }

            if (d == '(')
            {
                ++parenDepth;
                current.push_back(d);
            }
            else if (d == ')')
            {
                if (parenDepth == 0)
                {
                    closed = true;
                    break;
                }

                --parenDepth;
                current.push_back(d);
            }
            else if (d == ',' && parenDepth == 0)
            {
                arguments.push_back(trim(current));
                current.clear();
            }
            else
            {
                current.push_back(d);
            }
        }

        if (!closed)
        {
            result += word;
            continue;
        }

        if (!current.empty() || !arguments.empty())
            arguments.push_back(trim(current));

        // F() with one declared parameter counts as one empty arg.
        if (macro.parameters.size() == 1 && arguments.empty())
            arguments.push_back("");

        if (arguments.size() != macro.parameters.size())
        {
            result += word;
            continue;
        }

        // Substitute parameters in the macro body.
        std::string substituted;
        const std::string& body = macro.body;
        size_t b = 0;

        while (b < body.size())
        {
            char d = body[b];

            if (d == '"' || d == '\'')
            {
                char quote = d;
                substituted.push_back(d);
                ++b;

                while (b < body.size())
                {
                    char e = body[b];
                    substituted.push_back(e);

                    if (e == '\\' && b + 1 < body.size())
                    {
                        substituted.push_back(body[++b]);
                        ++b;
                        continue;
                    }

                    ++b;

                    if (e == quote)
                        break;
                }

                continue;
            }

            if (isIdentifierStart(d))
            {
                size_t wordStart = b;

                while (b < body.size() && isIdentifierChar(body[b]))
                {
                    ++b;
                }

                std::string bodyWord =
                    body.substr(wordStart, b - wordStart);

                bool replaced = false;

                for (size_t p = 0; p < macro.parameters.size(); ++p)
                {
                    if (macro.parameters[p] == bodyWord)
                    {
                        substituted += expandLine(arguments[p], depth + 1);
                        replaced = true;
                        break;
                    }
                }

                if (!replaced)
                    substituted += bodyWord;

                continue;
            }

            substituted.push_back(d);
            ++b;
        }

        result += expandLine(substituted, depth + 1);

        // Continue after the closing ')'.
        i = scan + 1;
    }

    return result;
}

// ============================================================
// #if / #elif expression evaluation
// ============================================================

bool Preprocessor::evaluateCondition(
    const std::string& expression) const
{
    std::string replaced;
    size_t i = 0;

    while (i < expression.size())
    {
        if (isIdentifierStart(expression[i]))
        {
            size_t start = i;

            while (i < expression.size() && isIdentifierChar(expression[i]))
            {
                ++i;
            }

            std::string word = expression.substr(start, i - start);

            if (word == "defined")
            {
                while (i < expression.size() &&
                       std::isspace(static_cast<unsigned char>(expression[i])))
                {
                    ++i;
                }

                bool hasParen = false;

                if (i < expression.size() && expression[i] == '(')
                {
                    hasParen = true;
                    ++i;

                    while (i < expression.size() &&
                           std::isspace(static_cast<unsigned char>(expression[i])))
                    {
                        ++i;
                    }
                }

                std::string name;

                while (i < expression.size() &&
                       isIdentifierChar(expression[i]))
                {
                    name.push_back(expression[i]);
                    ++i;
                }

                while (i < expression.size() &&
                       std::isspace(static_cast<unsigned char>(expression[i])))
                {
                    ++i;
                }

                if (hasParen && i < expression.size() &&
                    expression[i] == ')')
                {
                    ++i;
                }

                replaced += isDefined(name) ? "1" : "0";
            }
            else
            {
                replaced += word;
            }
        }
        else
        {
            replaced.push_back(expression[i]);
            ++i;
        }
    }

    replaced = expandLine(replaced);

    // Replace any remaining identifiers (e.g. undefined macros)
    // with zero.
    std::string numeric;

    for (size_t p = 0; p < replaced.size();)
    {
        if (isIdentifierStart(replaced[p]))
        {
            while (p < replaced.size() && isIdentifierChar(replaced[p]))
                ++p;

            numeric += "0";
        }
        else
        {
            numeric.push_back(replaced[p]);
            ++p;
        }
    }

    ConditionParser parser(numeric);

    return parser.parseOr() != 0;
}

// ============================================================
// Built-in headers
// ============================================================

std::string Preprocessor::builtinHeader(const std::string& name) const
{
    if (name == "stdio.h")
    {
        return
            "extern int printf(const char* format, ...);\n"
            "extern int fprintf(void* stream, const char* format, ...);\n"
            "extern int sprintf(char* buffer, const char* format, ...);\n"
            "extern int snprintf(char* buffer, int size, const char* format, ...);\n"
            "extern int scanf(const char* format, ...);\n"
            "extern int puts(const char* text);\n"
            "extern int putchar(int c);\n"
            "extern int getchar(void);\n";
    }

    if (name == "stdlib.h")
    {
        return
            "typedef unsigned long size_t;\n"
            "extern void* malloc(int size);\n"
            "extern void* calloc(int count, int size);\n"
            "extern void* realloc(void* pointer, int size);\n"
            "extern void free(void* pointer);\n"
            "extern void exit(int status);\n"
            "extern int atoi(const char* text);\n"
            "extern int abs(int value);\n"
            "extern int rand(void);\n"
            "extern void srand(int seed);\n";
    }

    if (name == "string.h")
    {
        return
            "extern int strlen(const char* text);\n"
            "extern int strcmp(const char* left, const char* right);\n"
            "extern int strncmp(const char* left, const char* right, int count);\n"
            "extern char* strcpy(char* destination, const char* source);\n"
            "extern char* strncpy(char* destination, const char* source, int count);\n"
            "extern char* strcat(char* destination, const char* source);\n";
    }

    if (name == "stddef.h")
    {
        return
            "typedef unsigned long size_t;\n"
            "#define NULL 0\n";
    }

    if (name == "stdint.h")
    {
        return
            "typedef signed char int8_t;\n"
            "typedef short int16_t;\n"
            "typedef int int32_t;\n"
            "typedef long long int64_t;\n"
            "typedef unsigned char uint8_t;\n"
            "typedef unsigned short uint16_t;\n"
            "typedef unsigned int uint32_t;\n"
            "typedef unsigned long long uint64_t;\n";
    }

    if (name == "limits.h")
    {
        return
            "#define CHAR_BIT 8\n"
            "#define SCHAR_MIN (-128)\n"
            "#define SCHAR_MAX 127\n"
            "#define UCHAR_MAX 255\n"
            "#define SHRT_MIN (-32768)\n"
            "#define SHRT_MAX 32767\n"
            "#define USHRT_MAX 65535\n"
            "#define INT_MIN (-2147483647 - 1)\n"
            "#define INT_MAX 2147483647\n"
            "#define UINT_MAX 4294967295\n"
            "#define LONG_MIN (-9223372036854775807L - 1)\n"
            "#define LONG_MAX 9223372036854775807L\n";
    }

    if (name == "stdbool.h")
    {
        return
            "#define bool int\n"
            "#define true 1\n"
            "#define false 0\n";
    }

    if (name == "stdarg.h")
    {
        // Variadic function declarations and calls are supported,
        // but the va_list access macros are not implemented.
        return "typedef char* va_list;\n";
    }

    return "";
}

// ============================================================
// #include handling
// ============================================================

bool Preprocessor::processInclude(
    const std::string& name,
    bool angled,
    const std::string& currentFile,
    std::string& output)
{
    if (name.empty())
        return false;

    std::string path;

    if (!angled)
    {
        if (!name.empty() && (name[0] == '/' || name[0] == '\\'))
        {
            path = name;
        }
        else
        {
            std::string directory = directoryOf(currentFile);

            if (!directory.empty())
                path = directory + "/" + name;
            else
                path = name;
        }

        std::ifstream test(path);

        if (!test.is_open())
            path.clear();
    }

    if (!path.empty())
    {
        // Prevent recursive inclusion loops.
        for (const std::string& included : includeStack)
        {
            if (included == path)
                return true;
        }

        std::ifstream file(path);

        if (!file.is_open())
            return false;

        std::string contents(
            (std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>());

        includeStack.push_back(path);
        output += processText(contents, path);
        includeStack.pop_back();

        return true;
    }

    // Built-in standard headers.
    std::string header = builtinHeader(name);

    if (!header.empty())
    {
        includeStack.push_back("<" + name + ">");
        output += processText(header, "<" + name + ">");
        includeStack.pop_back();

        return true;
    }

    return false;
}

// ============================================================
// Directive processing
// ============================================================

void Preprocessor::processDirective(
    const std::string& line,
    const std::string& filename,
    std::string& output)
{
    std::string rest = trim(line.substr(1));

    if (rest.empty())
        return;

    size_t pos = 0;

    while (pos < rest.size() &&
           std::isalpha(static_cast<unsigned char>(rest[pos])))
    {
        ++pos;
    }

    std::string directive = rest.substr(0, pos);
    std::string argument = trim(rest.substr(pos));

    if (directive == "ifdef" || directive == "ifndef")
    {
        bool parentActive = isActive();
        bool condition = isDefined(argument);

        if (directive == "ifndef")
            condition = !condition;

        bool active = parentActive && condition;

        conditionals.push_back({parentActive, active, active, false});
        return;
    }

    if (directive == "if")
    {
        bool parentActive = isActive();
        bool condition = evaluateCondition(argument);
        bool active = parentActive && condition;

        conditionals.push_back({parentActive, active, active, false});
        return;
    }

    if (directive == "elif")
    {
        if (conditionals.empty())
            return;

        Conditional& top = conditionals.back();

        if (top.elseSeen)
            return;

        if (top.anyTaken)
        {
            top.active = false;
        }
        else
        {
            bool condition = evaluateCondition(argument);
            top.active = top.parentActive && condition;

            if (condition)
                top.anyTaken = true;
        }

        return;
    }

    if (directive == "else")
    {
        if (conditionals.empty())
            return;

        Conditional& top = conditionals.back();

        if (top.elseSeen)
            return;

        top.elseSeen = true;
        top.active = top.parentActive && !top.anyTaken;
        top.anyTaken = true;

        return;
    }

    if (directive == "endif")
    {
        if (!conditionals.empty())
            conditionals.pop_back();

        return;
    }

    // Every other directive is ignored in an inactive region.
    if (!isActive())
        return;

    if (directive == "include")
    {
        std::string name;
        bool angled = false;

        if (!argument.empty() &&
            (argument[0] == '"' || argument[0] == '<'))
        {
            char closing = argument[0] == '"' ? '"' : '>';

            if (argument[0] == '<')
                angled = true;

            size_t end = argument.find(closing, 1);

            if (end != std::string::npos)
                name = argument.substr(1, end - 1);
        }

        if (!name.empty())
            processInclude(name, angled, filename, output);

        return;
    }

    if (directive == "define")
    {
        defineMacro(argument);
        return;
    }

    if (directive == "undef")
    {
        macros.erase(argument);
        return;
    }
}

// ============================================================
// Process a source text
// ============================================================

std::string Preprocessor::processText(
    const std::string& text,
    const std::string& filename)
{
    std::string clean = stripComments(text);

    // Join continued lines (backslash at end of line).
    std::vector<std::string> lines;
    std::string current;

    for (size_t i = 0; i < clean.size(); ++i)
    {
        char c = clean[i];

        if (c == '\\')
        {
            if (i + 1 < clean.size() && clean[i + 1] == '\n')
            {
                ++i;
                continue;
            }

            if (i + 2 < clean.size() &&
                clean[i + 1] == '\r' &&
                clean[i + 2] == '\n')
            {
                i += 2;
                continue;
            }
        }

        if (c == '\n')
        {
            lines.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(c);
        }
    }

    if (!current.empty())
        lines.push_back(current);

    std::string output;

    for (const std::string& line : lines)
    {
        size_t first = 0;

        while (first < line.size() &&
               std::isspace(static_cast<unsigned char>(line[first])))
        {
            ++first;
        }

        if (first < line.size() && line[first] == '#')
        {
            processDirective(line.substr(first), filename, output);
        }
        else if (isActive())
        {
            output += expandLine(line);
            output.push_back('\n');
        }
    }

    return output;
}

// ============================================================
// Public entry point
// ============================================================

std::string Preprocessor::preprocess(
    const std::string& source,
    const std::string& filename)
{
    macros.clear();
    conditionals.clear();
    includeStack.clear();

    includeStack.push_back(filename);
    std::string result = processText(source, filename);
    includeStack.pop_back();

    return result;
}
