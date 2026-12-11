#ifndef SEMANTIC_H
#define SEMANTIC_H

#include "ast.h"

#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
#include <cstdint>

// ============================================================
// Internal Type representation for fast O(1) comparisons
// ============================================================

enum class Type : uint8_t
{
    INT,
    BOOL,
    STRING,
    VOID,
    CHAR,
    FLOAT,
    DOUBLE,
    POINTER,
    STRUCT,
    UNION,
    ENUM,
    FUNCTION,
    UNKNOWN,
    TYPE_ERROR
};

// ============================================================
// Struct / union member
// ============================================================

struct FieldInfo
{
    std::string name;
    std::string typeStr = "int";
    int offset = 0;
    int size = 4;
    bool isArray = false;
    std::vector<int> dims;
};

// ============================================================
// Struct / union layout
// ============================================================

struct StructInfo
{
    std::string name;
    bool isUnion = false;
    int size = 0;
    int alignment = 1;
    std::vector<FieldInfo> fields;
    std::unordered_map<std::string, int> fieldIndex;
};

// ============================================================
// Function information
// ============================================================

struct SymbolInfo
{
    Type type = Type::UNKNOWN;
    std::string typeStr;
    bool isArray = false;
    int arraySize = 0;
    bool isPointer = false;
    Type pointsTo = Type::UNKNOWN;
    std::vector<int> dims;
    int elementSize = 4;
    bool isAggregate = false;
    int objectSize = 0;
};

struct FunctionInfo
{
    Type returnType = Type::INT;
    std::string returnTypeStr = "int";
    std::string functionPointerType; // e.g. int(*) for function-pointer variables

    std::vector<std::string> parameterNames;
    std::vector<Type> parameterTypes;
    std::vector<std::string> parameterTypeStrings;

    // True when the function is declared with '...'.
    bool variadic = false;

    // True when a body (not just a prototype) has been seen.
    bool defined = false;
};

// ============================================================
// Semantic Analyzer
// ============================================================

class SemanticAnalyzer
{
private:
    // --------------------------------------------------------
    // Stack of lexical scopes: variable name -> Type enum
    // --------------------------------------------------------
    std::vector<
        std::unordered_map<std::string, SymbolInfo>
    > scopes;

    // --------------------------------------------------------
    // Function table
    // --------------------------------------------------------
    std::unordered_map<std::string, FunctionInfo> functionTable;

    // --------------------------------------------------------
    // File-scope variables.  Looked up after local scopes so
    // functions can refer to globals declared later in the file.
    // --------------------------------------------------------
    std::unordered_map<std::string, SymbolInfo> globalSymbols;

    // --------------------------------------------------------
    // User-defined types
    // --------------------------------------------------------
    std::unordered_map<std::string, StructInfo> structTable;
    std::unordered_map<std::string, std::string> typedefAliases;
    std::unordered_map<std::string, long long> enumConstants;

    // --------------------------------------------------------
    // Type handling
    // --------------------------------------------------------
    void collectTypes(const std::vector<ASTNode*>& statements);
    void collectGlobals(const std::vector<ASTNode*>& statements);
    void registerStructDefinition(ASTNode* node);
    void registerEnumDefinition(ASTNode* node);
    bool evaluateConstantInt(ASTNode* node, long long& value);
    bool evaluateConstantBits(
        ASTNode* node,
        const std::string& typeStr,
        long long& value);
    void registerTypedef(ASTNode* node);

    std::string resolveTypeName(const std::string& typeStr) const;
    std::string stripPointers(const std::string& typeStr) const;
    std::string pointeeType(const std::string& typeStr) const;
    int typeSize(const std::string& typeStr) const;
    int typeAlignment(const std::string& typeStr) const;
    bool isAggregateType(const std::string& typeStr) const;
    bool isPointerType(const std::string& typeStr) const;

    // Attach absolute member offsets to initializer leaves.
    void annotateStructInitializer(
        ASTNode* list,
        const std::string& typeStr,
        int baseOffset);
    void annotateArrayInitializer(
        ASTNode* list,
        const std::string& elementType,
        int elementSize,
        const std::vector<int>& dims,
        size_t dimIndex,
        int baseOffset);
    const FieldInfo* findField(
        const std::string& structType,
        const std::string& member) const;
    std::string baseTypeString(const std::string& typeStr) const;
    void registerLocalTypes(ASTNode* node);

    // --------------------------------------------------------
    // Current function state
    // --------------------------------------------------------
    std::string currentFunctionName;
    Type currentReturnType;
    std::string currentReturnTypeStr;
    bool insideFunction;

    // --------------------------------------------------------
    // Errors
    // --------------------------------------------------------
    int errorCount;

    // --------------------------------------------------------
    // Function handling
    // --------------------------------------------------------
    void collectFunctions(const std::vector<ASTNode*>& statements);
    void analyzeFunction(ASTNode* node);

    // --------------------------------------------------------
    // Scope handling
    // --------------------------------------------------------
    void enterScope();
    void exitScope();

    bool declareVariable(
        const std::string& name,
        Type type,
        bool isArray = false,
        int arraySize = 0,
        const std::string& typeStr = "",
        Type pointsTo = Type::UNKNOWN,
        const std::vector<int>& dims = {},
        int elementSize = 4,
        bool isAggregate = false,
        int objectSize = 0
    );

    SymbolInfo lookupSymbol(const std::string& name);
    Type lookupVariable(const std::string& name);

    int loopDepth = 0;
    int switchDepth = 0;
    std::vector<std::string> declaredLabels;
    std::vector<std::string> usedLabels;

public:
    // --------------------------------------------------------
    // Fast Type helpers
    // --------------------------------------------------------
    static std::string typeToString(Type t);
    static Type stringToType(const std::string& str);

    static bool isNumericType(Type type);
    static bool isBooleanCompatible(Type type);
    static bool areTypesCompatible(Type expected, Type actual);

    // String compatibility overloads
    static bool isNumericType(const std::string& type)
    {
        return isNumericType(stringToType(type));
    }

    static bool isBooleanCompatible(const std::string& type)
    {
        return isBooleanCompatible(stringToType(type));
    }

    static bool areTypesCompatible(const std::string& expected, const std::string& actual)
    {
        return areTypesCompatible(stringToType(expected), stringToType(actual));
    }

    SemanticAnalyzer();

    bool analyze(const std::vector<ASTNode*>& statements);
    void analyzeNode(ASTNode* node);

    // Fast enum-based type evaluation
    Type evaluateNodeType(ASTNode* node);

    // Public API compatibility string method
    std::string evaluateType(ASTNode* node);

    int getErrorCount() const
    {
        return errorCount;
    }
};

#endif