#include "semantic.h"

#include <iostream>
#include <algorithm>
#include <functional>
#include <cctype>
#include <cstring>

// ============================================================
// Flatten an initializer list into its scalar leaves.
// ============================================================

static void collectInitializerLeaves(
    ASTNode* node,
    std::vector<ASTNode*>& leaves)
{
    if (!node)
        return;

    if (node->type == NodeType::INIT_LIST)
    {
        for (ASTNode* child : node->children)
            collectInitializerLeaves(child, leaves);

        return;
    }

    leaves.push_back(node);
}

// ============================================================
// Constructor
// ============================================================

SemanticAnalyzer::SemanticAnalyzer()
    : currentFunctionName(""),
      currentReturnType(Type::INT),
      currentReturnTypeStr("int"),
      insideFunction(false),
      errorCount(0)
{
    scopes.reserve(16);
    scopes.push_back({});
}

// ============================================================
// String to Type conversion
// ============================================================

Type SemanticAnalyzer::stringToType(const std::string& str)
{
    if (str.empty())
        return Type::UNKNOWN;

    // Function pointer type, e.g. "int(*)".
    if (str.find("(*)") != std::string::npos)
        return Type::POINTER;

    // Any pointer type.
    if (str.find('*') != std::string::npos)
        return Type::POINTER;

    if (str == "pointer")
        return Type::POINTER;

    if (str.rfind("struct", 0) == 0)
        return Type::STRUCT;

    if (str.rfind("union", 0) == 0)
        return Type::UNION;

    if (str.rfind("enum", 0) == 0)
        return Type::ENUM;

    // --------------------------------------------------------
    // Base type of a declaration with type modifiers:
    //
    //     const int        -> INT
    //     unsigned int     -> INT
    //     unsigned long    -> INT
    //     const char       -> CHAR
    // --------------------------------------------------------
    std::string reduced = str;
    reduced.erase(
        std::remove_if(reduced.begin(), reduced.end(), [](unsigned char c)
        {
            return c == '*' || c == '(' || c == ')';
        }),
        reduced.end());

    std::vector<std::string> words;
    std::string current;

    for (char c : reduced)
    {
        if (c == ' ')
        {
            if (!current.empty())
            {
                words.push_back(current);
                current.clear();
            }
        }
        else
        {
            current.push_back(c);
        }
    }

    if (!current.empty())
        words.push_back(current);

    for (const std::string& word : words)
    {
        if (word == "char")   return Type::CHAR;
        if (word == "double") return Type::DOUBLE;
        if (word == "float")  return Type::FLOAT;
        if (word == "bool")   return Type::BOOL;
        if (word == "string") return Type::STRING;
        if (word == "void")   return Type::VOID;
        if (word == "struct") return Type::STRUCT;
        if (word == "union")  return Type::UNION;
        if (word == "enum")   return Type::ENUM;
    }

    for (const std::string& word : words)
    {
        if (word == "int" ||
            word == "long" ||
            word == "short" ||
            word == "unsigned" ||
            word == "signed" ||
            word == "const")
        {
            return Type::INT;
        }
    }

    return Type::UNKNOWN;
}

// ============================================================
// Type to String conversion
// ============================================================

std::string SemanticAnalyzer::typeToString(Type t)
{
    switch (t)
    {
        case Type::INT:        return "int";
        case Type::BOOL:       return "bool";
        case Type::STRING:     return "string";
        case Type::VOID:       return "void";
        case Type::CHAR:       return "char";
        case Type::FLOAT:      return "float";
        case Type::DOUBLE:     return "double";
        case Type::POINTER:    return "pointer";
        case Type::STRUCT:     return "struct";
        case Type::UNION:      return "union";
        case Type::ENUM:       return "enum";
        case Type::FUNCTION:   return "function";
        default:               return "unknown";
    }
}

// ============================================================
// Numeric type check
// ============================================================

bool SemanticAnalyzer::isNumericType(Type type)
{
    return type == Type::INT ||
           type == Type::CHAR ||
           type == Type::FLOAT ||
           type == Type::DOUBLE ||
           type == Type::ENUM ||
           type == Type::BOOL;
}

// ============================================================
// Boolean compatibility check
// ============================================================

bool SemanticAnalyzer::isBooleanCompatible(Type type)
{
    // Any scalar value can be used as a condition in C: integers,
    // characters, enums, floating point values and pointers.
    return isNumericType(type) ||
           type == Type::POINTER;
}

// ============================================================
// Type compatibility check
// ============================================================

bool SemanticAnalyzer::areTypesCompatible(Type expected, Type actual)
{
    if (expected == Type::UNKNOWN || actual == Type::UNKNOWN ||
        expected == Type::TYPE_ERROR || actual == Type::TYPE_ERROR)
    {
        return true;
    }

    if (expected == actual)
    {
        return true;
    }

    // Integer / enum / bool conversions (assignment context).
    if (isNumericType(expected) && isNumericType(actual))
    {
        return true;
    }

    // Enum values behave like integers.
    if ((expected == Type::ENUM && isNumericType(actual)) ||
        (actual == Type::ENUM && isNumericType(expected)))
    {
        return true;
    }

    // Pointer to pointer, null/integer constant to pointer, and
    // string literals to character pointers.
    if (expected == Type::POINTER &&
        (actual == Type::POINTER ||
         actual == Type::INT ||
         actual == Type::STRING))
    {
        return true;
    }

    if (actual == Type::POINTER && expected == Type::INT)
    {
        return true;
    }

    // Struct/union assignment is validated using the full type
    // string in the declaration/assignment handlers.
    if ((expected == Type::STRUCT && actual == Type::STRUCT) ||
        (expected == Type::UNION && actual == Type::UNION))
    {
        return true;
    }

    return false;
}

// ============================================================
// Scope management
// ============================================================

void SemanticAnalyzer::enterScope()
{
    scopes.push_back({});
}

void SemanticAnalyzer::exitScope()
{
    if (scopes.size() > 1)
    {
        scopes.pop_back();
    }
}

bool SemanticAnalyzer::declareVariable(
    const std::string& name,
    Type type,
    bool isArray,
    int arraySize,
    const std::string& typeStr,
    Type pointsTo,
    const std::vector<int>& dims,
    int elementSize,
    bool isAggregate,
    int objectSize)
{
    if (scopes.empty())
        return false;

    auto& currentScope = scopes.back();

    if (currentScope.find(name) != currentScope.end())
    {
        std::cerr
            << "Semantic error: variable '"
            << name
            << "' is already declared in this scope.\n";

        ++errorCount;
        return false;
    }

    SymbolInfo info;
    info.type = type;
    info.isArray = isArray;
    info.arraySize = arraySize;
    info.isPointer = (type == Type::POINTER);
    info.typeStr = typeStr.empty() ? typeToString(type) : typeStr;
    info.pointsTo = pointsTo;
    info.dims = dims;
    info.elementSize = elementSize;
    info.isAggregate = isAggregate;
    info.objectSize = objectSize;

    currentScope[name] = info;
    return true;
}

SymbolInfo SemanticAnalyzer::lookupSymbol(const std::string& name)
{
    for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i)
    {
        auto it = scopes[i].find(name);

        if (it != scopes[i].end())
        {
            return it->second;
        }
    }

    auto globalIt = globalSymbols.find(name);

    if (globalIt != globalSymbols.end())
    {
        return globalIt->second;
    }

    return SymbolInfo{};
}

Type SemanticAnalyzer::lookupVariable(const std::string& name)
{
    return lookupSymbol(name).type;
}

// ============================================================
// Type helpers for user-defined types
// ============================================================

std::string SemanticAnalyzer::resolveTypeName(const std::string& typeStr) const
{
    auto it = typedefAliases.find(typeStr);

    if (it != typedefAliases.end())
        return it->second;

    return typeStr;
}

std::string SemanticAnalyzer::stripPointers(const std::string& typeStr) const
{
    std::string result = typeStr;

    // Remove function pointer suffix.
    size_t fn = result.find("(*)");
    if (fn != std::string::npos)
    {
        result.erase(fn);
    }

    while (!result.empty() && result.back() == '*')
    {
        result.pop_back();
    }

    return result;
}

std::string SemanticAnalyzer::pointeeType(const std::string& typeStr) const
{
    std::string result = typeStr;

    size_t fn = result.find("(*)");
    if (fn != std::string::npos)
    {
        return result.substr(0, fn);
    }

    if (!result.empty() && result.back() == '*')
    {
        result.pop_back();
    }

    return result;
}

int SemanticAnalyzer::typeSize(const std::string& typeStr) const
{
    if (typeStr.empty())
        return 4;

    if (typeStr.find("(*)") != std::string::npos ||
        typeStr.find('*') != std::string::npos)
    {
        return 8;
    }

    std::string base = stripPointers(typeStr);

    if (base.rfind("struct ", 0) == 0 ||
        base.rfind("union ", 0) == 0)
    {
        std::string tag = base.substr(base.find(' ') + 1);
        auto it = structTable.find(tag);

        if (it != structTable.end())
            return it->second.size;

        return 0;
    }

    if (base.rfind("enum ", 0) == 0)
        return 4;

    Type type = stringToType(base);

    if (type == Type::CHAR)
        return 1;

    if (type == Type::DOUBLE)
        return 8;

    if (type == Type::FLOAT)
        return 4;

    if (type == Type::BOOL)
        return 4;

    if (type == Type::POINTER)
        return 8;

    if (type == Type::VOID)
        return 0;

    if (base.find("short") != std::string::npos)
        return 2;

    if (base.find("long") != std::string::npos)
        return 8;

    return 4;
}

int SemanticAnalyzer::typeAlignment(const std::string& typeStr) const
{
    std::string base = stripPointers(typeStr);

    if (typeStr.find('*') != std::string::npos ||
        typeStr.find("(*)") != std::string::npos)
    {
        return 8;
    }

    if (base.rfind("struct ", 0) == 0 ||
        base.rfind("union ", 0) == 0)
    {
        std::string tag = base.substr(base.find(' ') + 1);
        auto it = structTable.find(tag);

        if (it != structTable.end())
            return std::max(1, it->second.alignment);
    }

    if (base.rfind("enum ", 0) == 0)
        return 4;

    int size = typeSize(typeStr);

    if (size <= 0)
        return 1;

    if (size > 8)
        return 8;

    return size;
}

const FieldInfo* SemanticAnalyzer::findField(
    const std::string& structType,
    const std::string& member) const
{
    std::string base = stripPointers(structType);

    if (base.rfind("struct ", 0) == 0 ||
        base.rfind("union ", 0) == 0)
    {
        base = base.substr(base.find(' ') + 1);
    }

    auto it = structTable.find(base);

    if (it == structTable.end())
        return nullptr;

    auto fieldIt = it->second.fieldIndex.find(member);

    if (fieldIt == it->second.fieldIndex.end())
        return nullptr;

    return &it->second.fields[fieldIt->second];
}

bool SemanticAnalyzer::isPointerType(const std::string& typeStr) const
{
    return typeStr.find('*') != std::string::npos;
}

bool SemanticAnalyzer::isAggregateType(const std::string& typeStr) const
{
    if (isPointerType(typeStr))
        return false;

    std::string base = stripPointers(typeStr);

    if (base.rfind("struct ", 0) == 0 ||
        base.rfind("union ", 0) == 0)
    {
        return true;
    }

    return false;
}

std::string SemanticAnalyzer::baseTypeString(const std::string& typeStr) const
{
    std::string base = pointeeType(typeStr);

    // Strip any remaining pointer markers.
    while (!base.empty() && base.back() == '*')
        base.pop_back();

    return base;
}

// ============================================================
// Register user-defined types
// ============================================================

void SemanticAnalyzer::registerStructDefinition(ASTNode* node)
{
    if (!node)
        return;

    StructInfo info;
    info.name = node->value;
    info.isUnion = (node->type == NodeType::UNION_DECL);

    int runningOffset = 0;
    int maxSize = 0;

    for (ASTNode* field : node->children)
    {
        if (!field || !field->left)
            continue;

        FieldInfo fieldInfo;
        fieldInfo.name = field->left->value;

        if (field->type == NodeType::ARRAY_DECL)
        {
            fieldInfo.typeStr = field->value;
            fieldInfo.isArray = true;

            std::vector<int> dims = field->dims;

            if (dims.empty() && field->right)
            {
                try
                {
                    dims.push_back(std::stoi(field->right->value));
                }
                catch (...)
                {
                    dims.push_back(0);
                }

                for (ASTNode* dimension : field->children)
                {
                    int value = 0;

                    try
                    {
                        value = std::stoi(dimension->value);
                    }
                    catch (...)
                    {
                        value = 0;
                    }

                    dims.push_back(value);
                }
            }

            int total = 1;

            for (int value : dims)
            {
                fieldInfo.dims.push_back(value);

                if (value > 0)
                    total *= value;
            }

            int elementSize = typeSize(fieldInfo.typeStr);
            fieldInfo.size = total * elementSize;
        }
        else
        {
            fieldInfo.typeStr = field->value;
            fieldInfo.size = typeSize(fieldInfo.typeStr);
        }

        if (fieldInfo.size <= 0)
        {
            std::cerr
                << "Semantic error: field '"
                << fieldInfo.name
                << "' has incomplete or void type '"
                << fieldInfo.typeStr
                << "'.\n";

            ++errorCount;
            fieldInfo.size = 4;
        }

        int alignment = typeAlignment(fieldInfo.typeStr);

        if (info.isUnion)
        {
            fieldInfo.offset = 0;
            maxSize = std::max(maxSize, fieldInfo.size);
        }
        else
        {
            runningOffset = (runningOffset + alignment - 1) &
                            ~(alignment - 1);

            fieldInfo.offset = runningOffset;
            runningOffset += fieldInfo.size;
        }

        info.alignment = std::max(info.alignment, alignment);
        info.fieldIndex[fieldInfo.name] = info.fields.size();
        info.fields.push_back(fieldInfo);
    }

    if (info.isUnion)
    {
        info.size = maxSize;
    }
    else
    {
        int align = std::max(1, info.alignment);
        info.size = (runningOffset + align - 1) & ~(align - 1);
    }

    structTable[info.name] = info;
}

// ============================================================
// Initializer layout annotations
// ============================================================

void SemanticAnalyzer::annotateStructInitializer(
    ASTNode* list,
    const std::string& typeStr,
    int baseOffset)
{
    if (!list || list->type != NodeType::INIT_LIST)
        return;

    std::string base = stripPointers(typeStr);

    if (base.rfind("struct ", 0) == 0 ||
        base.rfind("union ", 0) == 0)
    {
        base = base.substr(base.find(' ') + 1);
    }

    auto it = structTable.find(base);

    if (it == structTable.end())
        return;

    for (size_t i = 0;
         i < list->children.size() &&
         i < it->second.fields.size();
         ++i)
    {
        ASTNode* child = list->children[i];

        if (!child)
            continue;

        const FieldInfo& field = it->second.fields[i];
        int offset = baseOffset + field.offset;
        std::string fieldType = resolveTypeName(field.typeStr);

        if (child->type == NodeType::INIT_LIST &&
            isAggregateType(fieldType))
        {
            annotateStructInitializer(child, fieldType, offset);
        }
        else if (child->type == NodeType::INIT_LIST &&
                 field.isArray)
        {
            annotateArrayInitializer(
                child,
                fieldType,
                typeSize(fieldType),
                field.dims,
                0,
                offset);
        }
        else
        {
            evaluateNodeType(child);
            child->memberOffset = offset;
            child->memberType = fieldType;
        }
    }
}

void SemanticAnalyzer::annotateArrayInitializer(
    ASTNode* list,
    const std::string& elementType,
    int elementSize,
    const std::vector<int>& dims,
    size_t dimIndex,
    int baseOffset)
{
    if (!list || list->type != NodeType::INIT_LIST)
        return;

    // More than one dimension remains: nested braces group
    // sub-arrays.  Flat initializers are handled below.
    if (dimIndex + 1 < dims.size())
    {
        bool nested = false;

        for (ASTNode* child : list->children)
        {
            if (child && child->type == NodeType::INIT_LIST)
            {
                nested = true;
                break;
            }
        }

        if (nested)
        {
            int subSize = elementSize;

            for (size_t j = dimIndex + 1; j < dims.size(); ++j)
                subSize *= dims[j];

            for (size_t i = 0; i < list->children.size(); ++i)
            {
                ASTNode* child = list->children[i];

                if (!child || child->type != NodeType::INIT_LIST)
                    continue;

                annotateArrayInitializer(
                    child,
                    elementType,
                    elementSize,
                    dims,
                    dimIndex + 1,
                    baseOffset + static_cast<int>(i) * subSize);
            }

            return;
        }
    }

    bool aggregate = isAggregateType(elementType);

    for (size_t i = 0; i < list->children.size(); ++i)
    {
        ASTNode* child = list->children[i];

        if (!child)
            continue;

        int offset = baseOffset + static_cast<int>(i) * elementSize;

        if (aggregate && child->type == NodeType::INIT_LIST)
        {
            annotateStructInitializer(child, elementType, offset);
        }
        else
        {
            evaluateNodeType(child);
            child->memberOffset = offset;
            child->memberType = elementType;
        }
    }
}

// ============================================================
// Evaluate a floating-point constant expression.
// ============================================================

static bool evaluateConstantDouble(ASTNode* node, double& value)
{
    if (!node)
        return false;

    if (node->type == NodeType::NUMBER)
    {
        try
        {
            size_t used = 0;
            value = std::stod(node->value, &used);

            // Reject trailing characters that are not part of the
            // numeric literal (e.g. an identifier).
            while (used < node->value.size() &&
                   std::isspace(static_cast<unsigned char>(
                       node->value[used])))
            {
                ++used;
            }

            return used == node->value.size();
        }
        catch (...)
        {
            return false;
        }
    }

    if (node->type == NodeType::CAST)
    {
        return evaluateConstantDouble(node->left, value);
    }

    if (node->type == NodeType::BOOL_LITERAL)
    {
        value = node->value == "true" ? 1.0 : 0.0;
        return true;
    }

    if (node->type == NodeType::LOGICAL_NOT)
    {
        double operand = 0.0;

        if (!evaluateConstantDouble(node->left, operand))
            return false;

        value = operand == 0.0 ? 1.0 : 0.0;
        return true;
    }

    if (node->type != NodeType::BINARY_OP)
        return false;

    double left = 0.0;
    double right = 0.0;

    if (!evaluateConstantDouble(node->left, left) ||
        !evaluateConstantDouble(node->right, right))
    {
        return false;
    }

    if (node->value == "+") { value = left + right; return true; }
    if (node->value == "-") { value = left - right; return true; }
    if (node->value == "*") { value = left * right; return true; }

    if (node->value == "/")
    {
        if (right == 0.0)
            return false;

        value = left / right;
        return true;
    }

    return false;
}

// ============================================================
// ============================================================
// Evaluate an integer constant expression.
//
// Used for enum values such as:
//
//     enum E { N = -3, P = 1 << 4 };
// ============================================================

bool SemanticAnalyzer::evaluateConstantInt(
    ASTNode* node,
    long long& value)
{
    if (!node)
        return false;

    if (node->type == NodeType::NUMBER)
    {
        try
        {
            value = std::stoll(node->value);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    if (node->type == NodeType::IDENTIFIER)
    {
        auto it = enumConstants.find(node->value);

        if (it != enumConstants.end())
        {
            value = it->second;
            return true;
        }

        return false;
    }

    if (node->type == NodeType::CAST)
    {
        return evaluateConstantInt(node->left, value);
    }

    if (node->type == NodeType::LOGICAL_NOT)
    {
        long long operand = 0;

        if (!evaluateConstantInt(node->left, operand))
            return false;

        value = operand == 0 ? 1 : 0;
        return true;
    }

    if (node->type != NodeType::BINARY_OP)
        return false;

    long long left = 0;
    long long right = 0;

    if (!evaluateConstantInt(node->left, left) ||
        !evaluateConstantInt(node->right, right))
    {
        return false;
    }

    if (node->value == "+")  { value = left + right; return true; }
    if (node->value == "-")  { value = left - right; return true; }
    if (node->value == "*")  { value = left * right; return true; }
    if (node->value == "/")  { if (right == 0) return false; value = left / right; return true; }
    if (node->value == "%")  { if (right == 0) return false; value = left % right; return true; }
    if (node->value == "<<") { value = left << right; return true; }
    if (node->value == ">>") { value = left >> right; return true; }
    if (node->value == "&")  { value = left & right; return true; }
    if (node->value == "|")  { value = left | right; return true; }
    if (node->value == "^")  { value = left ^ right; return true; }

    return false;
}

// ============================================================
// Constant initializer bits for a scalar type.
//
// Floating-point globals are stored as their IEEE-754 bit pattern,
// which codegen emits with .long/.quad exactly like an integer.
// ============================================================

bool SemanticAnalyzer::evaluateConstantBits(
    ASTNode* node,
    const std::string& typeStr,
    long long& value)
{
    bool isFloat = typeStr.find("float") != std::string::npos &&
                   typeStr.find('*') == std::string::npos;
    bool isDouble = typeStr.find("double") != std::string::npos &&
                    typeStr.find('*') == std::string::npos;

    if (isFloat || isDouble)
    {
        double number = 0.0;

        if (!evaluateConstantDouble(node, number))
            return false;

        if (isFloat)
        {
            float f = static_cast<float>(number);
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            value = static_cast<long long>(bits);
        }
        else
        {
            uint64_t bits = 0;
            std::memcpy(&bits, &number, sizeof(bits));
            value = static_cast<long long>(bits);
        }

        return true;
    }

    return evaluateConstantInt(node, value);
}

void SemanticAnalyzer::registerEnumDefinition(ASTNode* node)
{
    if (!node)
        return;

    long long nextValue = 0;

    for (ASTNode* item : node->children)
    {
        if (!item)
            continue;

        long long value = nextValue;

        if (item->right)
        {
            long long explicitValue = 0;

            if (evaluateConstantInt(item->right, explicitValue))
                value = explicitValue;
        }

        enumConstants[item->value] = value;

        if (!item->right ||
            item->right->type != NodeType::NUMBER ||
            item->right->value != std::to_string(value))
        {
            freeAST(item->right);
            item->right = new ASTNode(NodeType::NUMBER, std::to_string(value));
        }

        nextValue = value + 1;
    }
}

void SemanticAnalyzer::registerTypedef(ASTNode* node)
{
    if (!node)
        return;

    if (node->left)
    {
        if (node->left->type == NodeType::STRUCT_DECL ||
            node->left->type == NodeType::UNION_DECL)
        {
            registerStructDefinition(node->left);
        }
        else if (node->left->type == NodeType::ENUM_DECL)
        {
            registerEnumDefinition(node->left);
        }
    }

    typedefAliases[node->value] = node->inferredType;
}

void SemanticAnalyzer::registerLocalTypes(ASTNode* node)
{
    if (!node)
        return;

    if (node->type == NodeType::STRUCT_DECL ||
        node->type == NodeType::UNION_DECL)
    {
        registerStructDefinition(node);

        if (node->left)
            registerLocalTypes(node->left);

        return;
    }

    if (node->type == NodeType::ENUM_DECL)
    {
        registerEnumDefinition(node);

        if (node->left)
            registerLocalTypes(node->left);

        return;
    }

    if (node->type == NodeType::TYPEDEF_DECL)
    {
        registerTypedef(node);

        if (node->left)
            registerLocalTypes(node->left);

        return;
    }

    if (node->type == NodeType::FUNCTION)
    {
        registerLocalTypes(node->left);
        return;
    }

    if (node->type == NodeType::BLOCK)
    {
        for (ASTNode* child : node->children)
        {
            registerLocalTypes(child);
        }
    }
}

void SemanticAnalyzer::collectTypes(const std::vector<ASTNode*>& statements)
{
    structTable.clear();
    typedefAliases.clear();
    enumConstants.clear();

    for (ASTNode* node : statements)
    {
        registerLocalTypes(node);
    }
}

// ============================================================
// Collect file-scope variables
//
// This runs before function bodies are analyzed so a function
// can refer to a global that is declared later in the file.
// ============================================================

void SemanticAnalyzer::collectGlobals(const std::vector<ASTNode*>& statements)
{
    globalSymbols.clear();

    auto addDeclaration = [&](ASTNode* node)
    {
        if (!node || !node->left)
            return;

        std::string name = node->left->value;

        if (node->type == NodeType::VAR_DECL)
        {
            std::string typeStr = resolveTypeName(
                node->value.empty() ? "int" : node->value);

            SymbolInfo info;
            info.type = stringToType(typeStr);
            info.typeStr = typeStr;
            info.isPointer = (info.type == Type::POINTER);
            info.isAggregate = isAggregateType(typeStr);
            info.objectSize = info.isAggregate ? typeSize(typeStr) : 0;
            info.elementSize = 4;

            if (info.isPointer)
            {
                info.pointsTo = stringToType(baseTypeString(typeStr));
            }

            globalSymbols[name] = info;
        }
        else if (node->type == NodeType::ARRAY_DECL)
        {
            std::string typeStr = resolveTypeName(
                node->value.empty() ? "int" : node->value);

            std::vector<int> dims = node->dims;

            if (dims.empty() && node->right)
            {
                try
                {
                    dims.push_back(std::stoi(node->right->value));
                }
                catch (...)
                {
                    dims.push_back(0);
                }
            }

            if (!dims.empty() && dims[0] <= 0 &&
                node->third && node->third->type == NodeType::INIT_LIST)
            {
                dims[0] = static_cast<int>(node->third->children.size());
            }

            int total = 1;

            for (int dimension : dims)
            {
                if (dimension <= 0)
                {
                    total = 0;
                    break;
                }

                total *= dimension;
            }

            int elementSize = typeSize(typeStr);

            SymbolInfo info;
            info.type = stringToType(typeStr);
            info.typeStr = typeStr;
            info.isArray = true;
            info.arraySize = total;
            info.dims = dims;
            info.elementSize = elementSize;
            info.objectSize = total * elementSize;

            globalSymbols[name] = info;
        }
    };

    for (ASTNode* node : statements)
    {
        if (!node)
            continue;

        if (node->type == NodeType::VAR_DECL ||
            node->type == NodeType::ARRAY_DECL)
        {
            if (node->isGlobal)
                addDeclaration(node);
        }
        else if (
            node->type == NodeType::STRUCT_DECL ||
            node->type == NodeType::UNION_DECL ||
            node->type == NodeType::ENUM_DECL ||
            node->type == NodeType::TYPEDEF_DECL)
        {
            if (node->left && node->left->type == NodeType::BLOCK)
            {
                for (ASTNode* child : node->left->children)
                    addDeclaration(child);
            }
            else if (node->left)
            {
                addDeclaration(node->left);
            }
        }
    }
}

// ============================================================
// Analyze program
// ============================================================

bool SemanticAnalyzer::analyze(const std::vector<ASTNode*>& statements)
{
    errorCount = 0;
    functionTable.clear();

    currentFunctionName = "";
    currentReturnType = Type::INT;
    currentReturnTypeStr = "int";
    insideFunction = false;

    scopes.clear();
    scopes.push_back({});

    loopDepth = 0;
    switchDepth = 0;
    declaredLabels.clear();
    usedLabels.clear();

    // 1. Collect all user-defined types (struct/union/enum/typedef)
    collectTypes(statements);

    // 2. Collect file-scope variables declared anywhere in the file
    collectGlobals(statements);

    // 3. Collect all function signatures first (allows mutual recursion)
    collectFunctions(statements);

    // 3. Analyze all top-level statements / function definitions
    for (ASTNode* statement : statements)
    {
        analyzeNode(statement);
    }

    return errorCount == 0;
}

// ============================================================
// Collect functions
// ============================================================

void SemanticAnalyzer::collectFunctions(const std::vector<ASTNode*>& statements)
{
    // Register built-in I/O functions
    if (functionTable.find("print") == functionTable.end())
    {
        FunctionInfo pInfo;
        pInfo.returnType = Type::VOID;
        pInfo.returnTypeStr = "void";
        pInfo.parameterNames.push_back("x");
        pInfo.parameterTypes.push_back(Type::INT);
        pInfo.parameterTypeStrings.push_back("int");
        functionTable["print"] = pInfo;
    }
    if (functionTable.find("printInt") == functionTable.end())
    {
        FunctionInfo pInfo;
        pInfo.returnType = Type::VOID;
        pInfo.returnTypeStr = "void";
        pInfo.parameterNames.push_back("x");
        pInfo.parameterTypes.push_back(Type::INT);
        pInfo.parameterTypeStrings.push_back("int");
        functionTable["printInt"] = pInfo;
    }

    for (ASTNode* node : statements)
    {
        if (!node || node->type != NodeType::FUNCTION)
        {
            continue;
        }

        std::string functionName = node->value;
        bool isDefinition = (node->left != nullptr);

        FunctionInfo info;

        if (node->fourth)
        {
            info.returnTypeStr = node->fourth->value;
            info.returnType = stringToType(info.returnTypeStr);
        }
        else
        {
            info.returnTypeStr = "int";
            info.returnType = Type::INT;
        }

        info.variadic = node->isVariadic;
        info.defined = isDefinition;

        for (ASTNode* parameter : node->children)
        {
            if (!parameter)
            {
                continue;
            }

            std::string parameterName = parameter->value;
            std::string parameterTypeStr = "int";

            if (parameter->fourth)
            {
                parameterTypeStr = parameter->fourth->value;
            }

            Type paramType = stringToType(parameterTypeStr);

            if (paramType == Type::VOID)
            {
                std::cerr
                    << "Type error: parameter '"
                    << parameterName
                    << "' of function '"
                    << functionName
                    << "' cannot be of type 'void'.\n";

                ++errorCount;
            }

            // Unnamed parameters are allowed in prototypes.
            if (!parameterName.empty())
            {
                for (const std::string& existingName : info.parameterNames)
                {
                    if (existingName == parameterName)
                    {
                        std::cerr
                            << "Semantic error: parameter '"
                            << parameterName
                            << "' appears more than once in function '"
                            << functionName
                            << "'.\n";

                        ++errorCount;
                    }
                }
            }

            info.parameterNames.push_back(parameterName);
            info.parameterTypes.push_back(paramType);
            info.parameterTypeStrings.push_back(parameterTypeStr);
        }

        auto existing = functionTable.find(functionName);

        if (existing != functionTable.end())
        {
            // Two definitions of the same function are invalid.
            if (existing->second.defined && isDefinition)
            {
                std::cerr
                    << "Semantic error: function '"
                    << functionName
                    << "' is already defined.\n";

                ++errorCount;
                continue;
            }

            // A prototype never overrides a definition.
            if (existing->second.defined && !isDefinition)
            {
                continue;
            }

            // Otherwise the new declaration (prototype or the
            // definition replacing an earlier prototype) wins.
        }

        functionTable[functionName] = info;
    }
}

// ============================================================
// Analyze function
// ============================================================

void SemanticAnalyzer::analyzeFunction(ASTNode* node)
{
    if (!node)
    {
        return;
    }

    // Prototype only: nothing to analyze.
    if (!node->left)
    {
        return;
    }

    std::string previousFunctionName = currentFunctionName;
    Type previousReturnType = currentReturnType;
    std::string previousReturnTypeStr = currentReturnTypeStr;
    bool previousInsideFunction = insideFunction;

    currentFunctionName = node->value;

    auto functionIt = functionTable.find(currentFunctionName);
    if (functionIt == functionTable.end())
    {
        return;
    }

    currentReturnType = functionIt->second.returnType;
    currentReturnTypeStr = functionIt->second.returnTypeStr;
    insideFunction = true;

    enterScope();

    for (size_t i = 0; i < functionIt->second.parameterNames.size(); ++i)
    {
        Type pType = functionIt->second.parameterTypes[i];
        std::string pStr = functionIt->second.parameterTypeStrings[i];
        Type pointsTo = Type::UNKNOWN;
        if (pType == Type::POINTER)
        {
            std::string base = pStr;
            while (!base.empty() && base.back() == '*')
                base.pop_back();
            pointsTo = stringToType(base);
        }

        declareVariable(
            functionIt->second.parameterNames[i],
            pType,
            false,
            0,
            pStr,
            pointsTo
        );
    }

    declaredLabels.clear();
    usedLabels.clear();

    analyzeNode(node->left);

    for (const auto& used : usedLabels)
    {
        bool found = false;
        for (const auto& decl : declaredLabels)
        {
            if (used == decl)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            std::cerr << "Semantic error: label '" << used << "' used but not defined.\n";
            ++errorCount;
        }
    }

    exitScope();

    currentFunctionName = previousFunctionName;
    currentReturnType = previousReturnType;
    currentReturnTypeStr = previousReturnTypeStr;
    insideFunction = previousInsideFunction;
}

// ============================================================
// Analyze AST node
// ============================================================

void SemanticAnalyzer::analyzeNode(ASTNode* node)
{
    if (!node)
    {
        return;
    }

    switch (node->type)
    {
        case NodeType::FUNCTION:
        {
            analyzeFunction(node);
            break;
        }

        // --------------------------------------------------------
        // Type definitions / declarations.
        //
        // The definitions themselves were registered in the
        // collectTypes() pass.  Any variables declared together
        // with the definition (``struct Point { ... } p;``) are
        // analyzed here.
        // --------------------------------------------------------
        case NodeType::STRUCT_DECL:
        case NodeType::UNION_DECL:
        case NodeType::ENUM_DECL:
        {
            if (node->left)
            {
                if (node->left->type == NodeType::BLOCK)
                {
                    for (ASTNode* child : node->left->children)
                    {
                        analyzeNode(child);
                    }
                }
                else
                {
                    analyzeNode(node->left);
                }
            }

            break;
        }

        case NodeType::TYPEDEF_DECL:
        {
            break;
        }

        case NodeType::VAR_DECL:
        {
            if (!node->left)
            {
                break;
            }

            std::string variableName = node->left->value;
            std::string declaredTypeStr = node->value.empty() ? "int" : node->value;
            declaredTypeStr = resolveTypeName(declaredTypeStr);

            bool isFunctionPointer =
                declaredTypeStr.find("(*)") != std::string::npos;

            Type declaredType = stringToType(declaredTypeStr);
            Type pointsTo = Type::UNKNOWN;

            if (declaredType == Type::POINTER)
            {
                std::string base = baseTypeString(declaredTypeStr);
                pointsTo = stringToType(base);
            }

            if (declaredType == Type::VOID)
            {
                std::cerr
                    << "Type error: variable '"
                    << variableName
                    << "' cannot be declared as void.\n";

                ++errorCount;
                break;
            }

            bool aggregate = isAggregateType(declaredTypeStr);
            int objectSize = aggregate ? typeSize(declaredTypeStr) : 0;

            node->size = objectSize;
            node->isAggregate = aggregate;
            node->elementSize = 4;

            declareVariable(
                variableName,
                declaredType,
                false,
                0,
                declaredTypeStr,
                pointsTo,
                {},
                4,
                aggregate,
                objectSize);

            if (node->right)
            {
                Type actualType = evaluateNodeType(node->right);

                if (aggregate)
                {
                    if (node->right->inferredType != declaredTypeStr &&
                        !node->right->inferredType.empty())
                    {
                        std::cerr
                            << "Type error: cannot initialize "
                            << declaredTypeStr
                            << " variable '"
                            << variableName
                            << "' with "
                            << node->right->inferredType
                            << ".\n";

                        ++errorCount;
                    }
                }
                else if (isFunctionPointer)
                {
                    // A function name or another function pointer is
                    // accepted for a function-pointer variable.
                    if (actualType != Type::POINTER &&
                        actualType != Type::TYPE_ERROR)
                    {
                        std::cerr
                            << "Type error: function-pointer variable '"
                            << variableName
                            << "' must be initialized with a function.\n";

                        ++errorCount;
                    }
                }
                else if (!areTypesCompatible(declaredType, actualType))
                {
                    std::cerr
                        << "Type error: cannot assign "
                        << typeToString(actualType)
                        << " to "
                        << declaredTypeStr
                        << " variable '"
                        << variableName
                        << "'.\n";

                    ++errorCount;
                }
            }

            // ----------------------------------------------------
            // Aggregate initializer:  struct P p = {1, 2};
            // ----------------------------------------------------
            if (node->third &&
                node->third->type == NodeType::INIT_LIST)
            {
                if (aggregate)
                {
                    annotateStructInitializer(
                        node->third,
                        declaredTypeStr,
                        0);
                }
            }

            // ----------------------------------------------------
            // Constant initializers for file-scope variables.
            // ----------------------------------------------------
            if (node->isGlobal)
            {
                if (node->right)
                {
                    long long value = 0;

                    if (evaluateConstantBits(
                            node->right,
                            declaredTypeStr,
                            value))
                    {
                        node->hasConstValue = true;
                        node->constValue = value;
                    }
                }

                if (node->third &&
                    node->third->type == NodeType::INIT_LIST)
                {
                    std::vector<ASTNode*> leaves;
                    collectInitializerLeaves(node->third, leaves);

                    bool allConstant = true;

                    for (ASTNode* leaf : leaves)
                    {
                        long long value = 0;
                        std::string leafType =
                            leaf->memberType.empty()
                                ? declaredTypeStr
                                : leaf->memberType;

                        if (!evaluateConstantBits(leaf, leafType, value))
                        {
                            allConstant = false;
                            break;
                        }

                        node->constValues.push_back(value);
                        node->constOffsets.push_back(leaf->memberOffset);
                        node->constWidths.push_back(typeSize(leafType));
                    }

                    node->hasConstValues = allConstant;
                }
            }

            break;
        }

        case NodeType::ARRAY_DECL:
        {
            if (!node->left || !node->right)
                break;

            std::string arrayName = node->left->value;
            std::string elementTypeStr =
                resolveTypeName(node->value.empty() ? "int" : node->value);
            Type elementType = stringToType(elementTypeStr);

            std::vector<int> dims = node->dims;

            if (dims.empty())
            {
                for (ASTNode* dimension : node->children)
                {
                    int value = 0;

                    if (dimension)
                    {
                        try
                        {
                            value = std::stoi(dimension->value);
                        }
                        catch (...)
                        {
                            value = 0;
                        }
                    }

                    dims.push_back(value);
                }
            }

            if (dims.empty())
            {
                try
                {
                    dims.push_back(std::stoi(node->right->value));
                }
                catch (...)
                {
                    dims.push_back(0);
                }
            }

            // Infer the outermost dimension from the initializer:
            //     int a[] = {1, 2, 3};
            //     char s[] = "text";
            if (dims[0] <= 0 && node->third &&
                node->third->type == NodeType::INIT_LIST)
            {
                if (node->third->children.size() == 1 &&
                    node->third->children[0] &&
                    node->third->children[0]->type ==
                        NodeType::STRING_LITERAL)
                {
                    dims[0] = static_cast<int>(
                        node->third->children[0]->value.size() + 1);
                }
                else
                {
                    dims[0] =
                        static_cast<int>(node->third->children.size());
                }

                node->right->value = std::to_string(dims[0]);
            }

            int total = 1;

            for (int dimension : dims)
            {
                if (dimension <= 0)
                {
                    total = 0;
                    break;
                }

                total *= dimension;
            }

            if (elementType == Type::VOID)
            {
                std::cerr
                    << "Type error: array '"
                    << arrayName
                    << "' cannot have element type void.\n";
                ++errorCount;
                break;
            }

            if (total <= 0)
            {
                std::cerr
                    << "Semantic error: array '"
                    << arrayName
                    << "' must have a positive size.\n";
                ++errorCount;
                break;
            }

            int elementSize = typeSize(elementTypeStr);

            node->dims = dims;
            node->elementSize = elementSize;
            node->size = total * elementSize;

            declareVariable(
                arrayName,
                elementType,
                true,
                total,
                elementTypeStr,
                Type::UNKNOWN,
                dims,
                elementSize,
                false,
                total * elementSize);

            if (node->third &&
                node->third->type == NodeType::INIT_LIST)
            {
                annotateArrayInitializer(
                    node->third,
                    elementTypeStr,
                    elementSize,
                    dims,
                    0,
                    0);
            }

            // Constant initializer data for a file-scope array.
            if (node->isGlobal &&
                node->third &&
                node->third->type == NodeType::INIT_LIST)
            {
                std::vector<ASTNode*> leaves;
                collectInitializerLeaves(node->third, leaves);

                bool allConstant = true;

                for (ASTNode* leaf : leaves)
                {
                    long long value = 0;
                    std::string leafType =
                        leaf->memberType.empty()
                            ? elementTypeStr
                            : leaf->memberType;

                    if (!evaluateConstantBits(leaf, leafType, value))
                    {
                        allConstant = false;
                        break;
                    }

                    node->constValues.push_back(value);
                    node->constOffsets.push_back(leaf->memberOffset);
                    node->constWidths.push_back(typeSize(leafType));
                }

                node->hasConstValues = allConstant;
            }

            break;
        }

        case NodeType::ASSIGN:
        {
            if (!node->left)
            {
                break;
            }

            // Array element / struct member assignment:
            //     arr[i] = value;
            //     s.x = value;
            //     p->x = value;
            if (node->left->type == NodeType::ARRAY_ACCESS ||
                node->left->type == NodeType::MEMBER_ACCESS ||
                node->left->type == NodeType::PTR_MEMBER_ACCESS)
            {
                Type elementType =
                    evaluateNodeType(node->left);

                Type actualType =
                    evaluateNodeType(node->right);

                if (!areTypesCompatible(elementType, actualType))
                {
                    std::cerr
                        << "Type error: cannot assign "
                        << typeToString(actualType)
                        << " to lvalue of type "
                        << typeToString(elementType)
                        << ".\n";

                    ++errorCount;
                }

                // A struct/union member or array element assignment
                // is a whole-object copy, not a scalar store.
                if (isAggregateType(node->left->inferredType))
                {
                    node->isAggregate = true;
                    node->size =
                        node->left->size > 0
                            ? node->left->size
                            : typeSize(node->left->inferredType);
                    node->elementSize = node->size;
                }

                break;
            }

            // Dereference assignment:
            //     *p = value;
            if (node->left->type == NodeType::DEREFERENCE)
            {
                Type targetType =
                    evaluateNodeType(node->left);

                Type actualType =
                    evaluateNodeType(node->right);

                if (!areTypesCompatible(targetType, actualType))
                {
                    std::cerr
                        << "Type error: cannot assign "
                        << typeToString(actualType)
                        << " to dereferenced pointer of type "
                        << typeToString(targetType)
                        << ".\n";

                    ++errorCount;
                }

                if (isAggregateType(node->left->inferredType))
                {
                    node->isAggregate = true;
                    node->size =
                        node->left->size > 0
                            ? node->left->size
                            : node->left->elementSize > 0
                                  ? node->left->elementSize
                                  : typeSize(node->left->inferredType);
                    node->elementSize = node->size;
                }

                break;
            }

            std::string variableName = node->left->value;

            SymbolInfo symbol = lookupSymbol(variableName);
            Type variableType = symbol.type;

            if (variableType == Type::UNKNOWN)
            {
                std::cerr
                    << "Semantic error: variable '"
                    << variableName
                    << "' used before declaration!\n";

                ++errorCount;

                if (node->right)
                {
                    evaluateNodeType(node->right);
                }

                break;
            }

            // Record the target type so that IR/code generation can
            // convert the assigned value (float/double/int).
            node->left->inferredType =
                symbol.typeStr.empty()
                    ? typeToString(variableType)
                    : symbol.typeStr;

            Type actualType = evaluateNodeType(node->right);

            if (symbol.isAggregate)
            {
                // Whole struct/union assignment is lowered to a
                // byte-wise object copy in IR generation.
                node->isAggregate = true;
                node->size = symbol.objectSize;
                node->elementSize = symbol.objectSize;
            }
            else if (!areTypesCompatible(variableType, actualType))
            {
                std::cerr
                    << "Type error: cannot assign "
                    << typeToString(actualType)
                    << " to variable '"
                    << variableName
                    << "' of type "
                    << typeToString(variableType)
                    << ".\n";

                ++errorCount;
            }

            break;
        }

        case NodeType::IF:
        {
            Type conditionType = evaluateNodeType(node->left);

            if (!isBooleanCompatible(conditionType) &&
                conditionType != Type::UNKNOWN &&
                conditionType != Type::TYPE_ERROR)
            {
                std::cerr
                    << "Type error: condition of 'if' must be bool or int, but got "
                    << typeToString(conditionType)
                    << ".\n";

                ++errorCount;
            }

            analyzeNode(node->right);

            if (node->third)
            {
                analyzeNode(node->third);
            }

            break;
        }

        case NodeType::WHILE:
        {
            Type conditionType = evaluateNodeType(node->left);

            if (!isBooleanCompatible(conditionType) &&
                conditionType != Type::UNKNOWN &&
                conditionType != Type::TYPE_ERROR)
            {
                std::cerr
                    << "Type error: condition of 'while' must be bool or int, but got "
                    << typeToString(conditionType)
                    << ".\n";

                ++errorCount;
            }

            loopDepth++;
            analyzeNode(node->right);
            loopDepth--;

            break;
        }

        case NodeType::DO_WHILE:
        {
            loopDepth++;
            analyzeNode(node->right);
            loopDepth--;

            Type conditionType = evaluateNodeType(node->left);

            if (!isBooleanCompatible(conditionType) &&
                conditionType != Type::UNKNOWN &&
                conditionType != Type::TYPE_ERROR)
            {
                std::cerr
                    << "Type error: condition of 'do-while' must be bool or int, but got "
                    << typeToString(conditionType)
                    << ".\n";

                ++errorCount;
            }

            break;
        }

        case NodeType::FOR:
        {
            enterScope();

            declaredLabels.clear();
    usedLabels.clear();

    analyzeNode(node->left);

    for (const auto& used : usedLabels)
    {
        bool found = false;
        for (const auto& decl : declaredLabels)
        {
            if (used == decl)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            std::cerr << "Semantic error: label '" << used << "' used but not defined.\n";
            ++errorCount;
        }
    }

            if (node->right)
            {
                Type conditionType = evaluateNodeType(node->right);

                if (!isBooleanCompatible(conditionType) &&
                    conditionType != Type::UNKNOWN &&
                    conditionType != Type::TYPE_ERROR)
                {
                    std::cerr
                        << "Type error: condition of 'for' must be bool or int, but got "
                        << typeToString(conditionType)
                        << ".\n";

                    ++errorCount;
                }
            }

            analyzeNode(node->third);
            loopDepth++;
            analyzeNode(node->fourth);
            loopDepth--;

            exitScope();

            break;
        }

        case NodeType::BREAK:
        {
            if (loopDepth == 0 && switchDepth == 0)
            {
                std::cerr << "Semantic error: 'break' statement not within a loop or switch.\n";
                ++errorCount;
            }
            break;
        }

        case NodeType::CONTINUE:
        {
            if (loopDepth == 0)
            {
                std::cerr << "Semantic error: 'continue' statement not within a loop.\n";
                ++errorCount;
            }
            break;
        }

        case NodeType::SWITCH:
        {
            Type switchType = evaluateNodeType(node->left);
            if (switchType != Type::INT && switchType != Type::CHAR &&
                switchType != Type::UNKNOWN && switchType != Type::TYPE_ERROR)
            {
                std::cerr << "Type error: switch quantity not an integer.\n";
                ++errorCount;
            }

            switchDepth++;
            for (ASTNode* child : node->children)
            {
                if (!child) continue;
                if (child->type == NodeType::CASE)
                {
                    Type caseType = evaluateNodeType(child->left);
                    if (caseType != Type::INT && caseType != Type::CHAR &&
                        caseType != Type::UNKNOWN && caseType != Type::TYPE_ERROR)
                    {
                        std::cerr << "Type error: case label does not reduce to an integer.\n";
                        ++errorCount;
                    }
                }
                for (ASTNode* stmt : child->children)
                {
                    analyzeNode(stmt);
                }
            }
            switchDepth--;
            break;
        }

        case NodeType::GOTO:
        {
            usedLabels.push_back(node->value);
            break;
        }

        case NodeType::LABEL_STMT:
        {
            for (const auto& lbl : declaredLabels)
            {
                if (lbl == node->value)
                {
                    std::cerr << "Semantic error: duplicate label '" << node->value << "'.\n";
                    ++errorCount;
                    break;
                }
            }
            declaredLabels.push_back(node->value);
            break;
        }

        case NodeType::RETURN:
        {
            if (!insideFunction)
            {
                if (node->left)
                {
                    evaluateNodeType(node->left);
                }
                break;
            }

            Type actualType = Type::VOID;

            if (node->left)
            {
                actualType = evaluateNodeType(node->left);
            }

            if (currentReturnType == Type::VOID)
            {
                if (actualType != Type::VOID)
                {
                    std::cerr
                        << "Type error: function '"
                        << currentFunctionName
                        << "' has void return type and cannot return a value.\n";

                    ++errorCount;
                }
            }
            else
            {
                if (actualType == Type::VOID)
                {
                    std::cerr
                        << "Type error: function '"
                        << currentFunctionName
                        << "' must return "
                        << currentReturnTypeStr
                        << ", but returned void.\n";

                    ++errorCount;
                }
                else if (!areTypesCompatible(currentReturnType, actualType))
                {
                    std::cerr
                        << "Type error: function '"
                        << currentFunctionName
                        << "' must return "
                        << currentReturnTypeStr
                        << ", but returned "
                        << typeToString(actualType)
                        << ".\n";

                    ++errorCount;
                }
            }

            break;
        }

        case NodeType::BLOCK:
        {
            enterScope();

            for (ASTNode* child : node->children)
            {
                analyzeNode(child);
            }

            exitScope();

            break;
        }

        default:
        {
            evaluateNodeType(node);
            break;
        }
    }
}

// ============================================================
// Evaluate expression type
// ============================================================

Type SemanticAnalyzer::evaluateNodeType(ASTNode* node)
{
    if (!node)
    {
        return Type::UNKNOWN;
    }

    switch (node->type)
    {
        case NodeType::NUMBER:
        {
            // A numeric literal containing a decimal point or an
            // exponent is a double-precision floating-point constant.
            bool isFloating =
                node->value.find('.') != std::string::npos ||
                node->value.find('e') != std::string::npos ||
                node->value.find('E') != std::string::npos;

            node->inferredType = isFloating ? "double" : "int";
            return isFloating ? Type::DOUBLE : Type::INT;
        }

        case NodeType::STRING_LITERAL:
        {
            node->inferredType = "string";
            return Type::STRING;
        }

        case NodeType::BOOL_LITERAL:
        {
            node->inferredType = "bool";
            return Type::BOOL;
        }

        case NodeType::ARRAY_ACCESS:
        {
            std::string elementTypeStr = "int";

            // ----------------------------------------------------
            // a[i]  /  matrix[i][j]
            // ----------------------------------------------------
            if (!node->value.empty())
            {
                SymbolInfo info =
                    lookupSymbol(node->value);

                if (info.type == Type::UNKNOWN)
                {
                    std::cerr
                        << "Semantic error: array '"
                        << node->value
                        << "' used before declaration.\n";
                    ++errorCount;
                    return Type::UNKNOWN;
                }

                if (info.isArray)
                {
                    elementTypeStr = info.typeStr;
                    node->dims = info.dims;
                    node->elementSize = info.elementSize;
                }
                else if (info.type == Type::POINTER)
                {
                    node->throughPointer = true;
                    elementTypeStr = pointeeType(info.typeStr);
                    node->elementSize = typeSize(elementTypeStr);
                }
                else
                {
                    std::cerr
                        << "Semantic error: '"
                        << node->value
                        << "' is not an array or pointer.\n";
                    ++errorCount;
                    return Type::TYPE_ERROR;
                }
            }
            // ----------------------------------------------------
            // expression[i]  (pointer returned by a function, etc.)
            // ----------------------------------------------------
            else if (node->third)
            {
                Type baseType = evaluateNodeType(node->third);
                std::string baseStr = node->third->inferredType;

                // An array member such as b.nodes behaves like an
                // array rather than a pointer.
                if (!node->third->dims.empty())
                {
                    node->dims = node->third->dims;
                    node->elementSize = node->third->elementSize;
                }

                if (!node->dims.empty())
                {
                    elementTypeStr = baseStr;
                }
                else
                {
                    node->throughPointer = true;

                    if (baseType != Type::POINTER &&
                        baseType != Type::UNKNOWN &&
                        baseType != Type::TYPE_ERROR)
                    {
                        std::cerr
                            << "Type error: subscripted value is not an array or pointer.\n";
                        ++errorCount;
                        return Type::TYPE_ERROR;
                    }

                    elementTypeStr = pointeeType(baseStr);
                    node->elementSize = typeSize(elementTypeStr);
                }
            }
            else
            {
                return Type::TYPE_ERROR;
            }

            // Validate every index expression.
            std::vector<ASTNode*> indices;

            if (node->left)
            {
                indices.push_back(node->left);
            }

            for (ASTNode* index : node->children)
            {
                indices.push_back(index);
            }

            for (ASTNode* index : indices)
            {
                Type indexType = evaluateNodeType(index);

                if (indexType != Type::INT &&
                    indexType != Type::CHAR &&
                    indexType != Type::ENUM &&
                    indexType != Type::UNKNOWN &&
                    indexType != Type::TYPE_ERROR)
                {
                    std::cerr
                        << "Type error: array index for '"
                        << node->value
                        << "' must be an integer.\n";
                    ++errorCount;
                    return Type::TYPE_ERROR;
                }
            }

            elementTypeStr = resolveTypeName(elementTypeStr);

            node->inferredType = elementTypeStr;
            node->memberType = elementTypeStr;

            // Size of the selected sub-object.  For a multi-
            // dimensional array, a[i] still denotes an array.
            int indexCount = node->left ? 1 : 0;
            indexCount += static_cast<int>(node->children.size());

            int objectSize = node->elementSize > 0
                                 ? node->elementSize
                                 : typeSize(elementTypeStr);

            if (!node->dims.empty())
            {
                for (size_t i = static_cast<size_t>(indexCount);
                     i < node->dims.size();
                     ++i)
                {
                    objectSize *= node->dims[i];
                }
            }

            node->size = objectSize;

            return stringToType(elementTypeStr);
        }

        // --------------------------------------------------------
        // sizeof(type) / sizeof expression
        // --------------------------------------------------------
        case NodeType::SIZEOF:
        {
            int size = 0;

            if (node->left)
            {
                evaluateNodeType(node->left);

                std::string typeStr = node->left->inferredType;

                if (typeStr.empty())
                    typeStr = "int";

                size = typeSize(typeStr);

                // Arrays and array members contribute their full
                // object size rather than a single element.
                if (node->left->type == NodeType::IDENTIFIER)
                {
                    SymbolInfo info = lookupSymbol(node->left->value);

                    if (info.isArray || info.isAggregate)
                        size = info.objectSize;
                }
                else if (node->left->type == NodeType::ARRAY_ACCESS ||
                         node->left->type == NodeType::MEMBER_ACCESS ||
                         node->left->type == NodeType::PTR_MEMBER_ACCESS)
                {
                    if (node->left->size > 0)
                        size = node->left->size;
                }
            }
            else
            {
                std::string typeStr = resolveTypeName(node->value);

                if (typeStr.find('[') != std::string::npos)
                {
                    // Rare: sizeof of an array type string.
                    typeStr = typeStr.substr(0, typeStr.find('['));
                }

                size = typeSize(typeStr);
            }

            if (size <= 0)
                size = 4;

            node->size = size;
            node->inferredType = "int";

            return Type::INT;
        }

        // --------------------------------------------------------
        // Cast: (type) expression
        // --------------------------------------------------------
        case NodeType::CAST:
        {
            if (node->left)
            {
                evaluateNodeType(node->left);
            }

            std::string target = resolveTypeName(node->value);

            node->inferredType = target;

            return stringToType(target);
        }

        // --------------------------------------------------------
        // Struct / union member access:  s.member
        // --------------------------------------------------------
        case NodeType::MEMBER_ACCESS:
        {
            if (!node->left)
            {
                return Type::TYPE_ERROR;
            }

            evaluateNodeType(node->left);

            std::string baseStr = node->left->inferredType;

            if (baseStr.empty() && node->left->type == NodeType::IDENTIFIER)
            {
                baseStr = lookupSymbol(node->left->value).typeStr;
            }

            if (isPointerType(baseStr))
            {
                std::cerr
                    << "Type error: '"
                    << node->left->value
                    << "' is a pointer; use '->' instead of '.'.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            const FieldInfo* field = findField(baseStr, node->value);

            if (!field)
            {
                std::cerr
                    << "Semantic error: '"
                    << baseStr
                    << "' has no member named '"
                    << node->value
                    << "'.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            node->memberOffset = field->offset;
            node->memberType = resolveTypeName(field->typeStr);
            node->dims = field->dims;
            node->elementSize = field->isArray
                                    ? typeSize(node->memberType)
                                    : field->size;
            node->size = field->size;
            node->inferredType = node->memberType;

            return stringToType(node->memberType);
        }

        // --------------------------------------------------------
        // Struct / union member access through a pointer: p->member
        // --------------------------------------------------------
        case NodeType::PTR_MEMBER_ACCESS:
        {
            if (!node->left)
            {
                return Type::TYPE_ERROR;
            }

            Type baseType = evaluateNodeType(node->left);
            std::string baseStr = node->left->inferredType;

            if (baseStr.empty() && node->left->type == NodeType::IDENTIFIER)
            {
                baseStr = lookupSymbol(node->left->value).typeStr;
            }

            if (baseType != Type::POINTER &&
                baseType != Type::UNKNOWN &&
                baseType != Type::TYPE_ERROR)
            {
                std::cerr
                    << "Type error: '->' requires a pointer operand.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            std::string pointee = pointeeType(baseStr);
            const FieldInfo* field = findField(pointee, node->value);

            if (!field)
            {
                std::cerr
                    << "Semantic error: '"
                    << pointee
                    << "' has no member named '"
                    << node->value
                    << "'.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            node->memberOffset = field->offset;
            node->memberType = resolveTypeName(field->typeStr);
            node->dims = field->dims;
            node->elementSize = field->isArray
                                    ? typeSize(node->memberType)
                                    : field->size;
            node->size = field->size;
            node->inferredType = node->memberType;

            return stringToType(node->memberType);
        }

        case NodeType::INIT_LIST:
        {
            for (ASTNode* child : node->children)
            {
                evaluateNodeType(child);
            }

            return Type::UNKNOWN;
        }

        case NodeType::ADDRESS_OF:
        {
            if (!node->left)
            {
                return Type::TYPE_ERROR;
            }

            if (node->left->type != NodeType::IDENTIFIER &&
                node->left->type != NodeType::ARRAY_ACCESS &&
                node->left->type != NodeType::DEREFERENCE &&
                node->left->type != NodeType::MEMBER_ACCESS &&
                node->left->type != NodeType::PTR_MEMBER_ACCESS)
            {
                std::cerr << "Semantic error: cannot take address of non-lvalue.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            evaluateNodeType(node->left);

            node->inferredType = node->left->inferredType + "*";
            return Type::POINTER;
        }

        case NodeType::DEREFERENCE:
        {
            if (!node->left)
            {
                return Type::TYPE_ERROR;
            }

            Type ptrType = evaluateNodeType(node->left);
            if (ptrType != Type::POINTER && ptrType != Type::UNKNOWN && ptrType != Type::TYPE_ERROR)
            {
                std::cerr << "Type error: cannot dereference non-pointer type '"
                          << typeToString(ptrType) << "'.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            std::string pointedTypeStr;

            // Dereferencing a function pointer yields the function
            // itself (the same address), not a memory load.
            if (node->left->inferredType.find("(*)") != std::string::npos)
            {
                node->inferredType = node->left->inferredType;
                return Type::POINTER;
            }

            if (node->left->type == NodeType::IDENTIFIER)
            {
                SymbolInfo info = lookupSymbol(node->left->value);

                if (info.typeStr.find("(*)") != std::string::npos)
                {
                    node->inferredType = info.typeStr;
                    return Type::POINTER;
                }

                if (info.pointsTo != Type::UNKNOWN)
                {
                    pointedTypeStr = info.typeStr;

                    if (isPointerType(pointedTypeStr))
                        pointedTypeStr = pointeeType(pointedTypeStr);
                }
            }

            if (pointedTypeStr.empty())
            {
                pointedTypeStr = pointeeType(node->left->inferredType);
            }

            if (pointedTypeStr.empty() ||
                pointedTypeStr == "pointer")
            {
                pointedTypeStr = "int";
            }

            pointedTypeStr = resolveTypeName(pointedTypeStr);

            node->inferredType = pointedTypeStr;
            node->elementSize = typeSize(pointedTypeStr);

            return stringToType(pointedTypeStr);
        }

        case NodeType::FUNCTION_REF:
        {
            node->inferredType = "fnptr";
            return Type::POINTER;
        }

        case NodeType::IDENTIFIER:
        {
            SymbolInfo symbol = lookupSymbol(node->value);
            Type type = symbol.type;

            if (type == Type::UNKNOWN)
            {
                // Enum constants behave like integer literals.
                auto enumIt = enumConstants.find(node->value);

                if (enumIt != enumConstants.end())
                {
                    node->type = NodeType::NUMBER;
                    node->value = std::to_string(enumIt->second);
                    node->inferredType = "int";
                    return Type::INT;
                }

                // A function name used as a value decays to a
                // function pointer.
                if (functionTable.find(node->value) != functionTable.end())
                {
                    node->type = NodeType::FUNCTION_REF;
                    node->inferredType = "fnptr";
                    return Type::POINTER;
                }

                std::cerr
                    << "Semantic error: variable '"
                    << node->value
                    << "' used before declaration!\n";

                ++errorCount;

                node->inferredType = "unknown";
                return Type::UNKNOWN;
            }

            node->inferredType =
                symbol.typeStr.empty()
                    ? typeToString(type)
                    : symbol.typeStr;

            if (symbol.isArray || symbol.isAggregate)
            {
                node->size = symbol.objectSize;
                node->elementSize = symbol.elementSize;
                node->dims = symbol.dims;
            }

            return type;
        }

        // --------------------------------------------------------
        // Conditional (ternary) expression:  cond ? a : b
        // --------------------------------------------------------
        case NodeType::TERNARY:
        {
            Type conditionType = evaluateNodeType(node->left);

            if (!isBooleanCompatible(conditionType) &&
                conditionType != Type::UNKNOWN &&
                conditionType != Type::TYPE_ERROR)
            {
                std::cerr
                    << "Type error: condition of '?:' must be bool or int, but got "
                    << typeToString(conditionType)
                    << ".\n";

                ++errorCount;
            }

            Type trueType = evaluateNodeType(node->right);
            Type falseType = evaluateNodeType(node->third);

            if (trueType == Type::UNKNOWN || falseType == Type::UNKNOWN ||
                trueType == Type::TYPE_ERROR || falseType == Type::TYPE_ERROR)
            {
                node->inferredType =
                    node->right && !node->right->inferredType.empty()
                        ? node->right->inferredType
                        : "int";

                return trueType == Type::TYPE_ERROR ||
                               falseType == Type::TYPE_ERROR
                           ? Type::TYPE_ERROR
                           : Type::UNKNOWN;
            }

            if (trueType == falseType)
            {
                node->inferredType = node->right->inferredType;
                return trueType;
            }

            if (isNumericType(trueType) && isNumericType(falseType))
            {
                if (trueType == Type::DOUBLE || falseType == Type::DOUBLE)
                {
                    node->inferredType = "double";
                    return Type::DOUBLE;
                }

                if (trueType == Type::FLOAT || falseType == Type::FLOAT)
                {
                    node->inferredType = "float";
                    return Type::FLOAT;
                }

                node->inferredType = "int";
                return Type::INT;
            }

            if (trueType == Type::POINTER && falseType == Type::POINTER)
            {
                node->inferredType =
                    !node->right->inferredType.empty()
                        ? node->right->inferredType
                        : node->third->inferredType;

                return Type::POINTER;
            }

            // A null pointer constant may be mixed with a pointer:
            //     cond ? ptr : 0
            //     cond ? 0 : ptr
            long long constant = 0;

            if (trueType == Type::POINTER &&
                isNumericType(falseType) &&
                evaluateConstantInt(node->third, constant) &&
                constant == 0)
            {
                node->inferredType = node->right->inferredType;
                return Type::POINTER;
            }

            if (falseType == Type::POINTER &&
                isNumericType(trueType) &&
                evaluateConstantInt(node->right, constant) &&
                constant == 0)
            {
                node->inferredType = node->third->inferredType;
                return Type::POINTER;
            }

            std::cerr
                << "Type error: branches of '?:' have incompatible types "
                << typeToString(trueType)
                << " and "
                << typeToString(falseType)
                << ".\n";

            ++errorCount;
            return Type::TYPE_ERROR;
        }

        // --------------------------------------------------------
        // Comma expression: evaluate the left for side effects and
        // yield the type / value of the right operand.
        // --------------------------------------------------------
        case NodeType::COMMA:
        {
            evaluateNodeType(node->left);

            Type rightType = evaluateNodeType(node->right);

            if (node->right)
            {
                node->inferredType = node->right->inferredType;
            }

            return rightType;
        }

        // --------------------------------------------------------
        // Assignment used inside another expression:
        //     (x = 1) + 2
        //     c ? (x = 1) : (x = 2)
        //     (x = 1, x + 1)
        // --------------------------------------------------------
        case NodeType::ASSIGN:
        {
            if (!node->left)
            {
                return Type::UNKNOWN;
            }

            Type targetType = evaluateNodeType(node->left);
            Type actualType = node->right
                                  ? evaluateNodeType(node->right)
                                  : Type::VOID;

            if (!areTypesCompatible(targetType, actualType))
            {
                std::cerr
                    << "Type error: cannot assign "
                    << typeToString(actualType)
                    << " to lvalue of type "
                    << typeToString(targetType)
                    << ".\n";

                ++errorCount;
            }

            if (node->left->type == NodeType::ARRAY_ACCESS ||
                node->left->type == NodeType::MEMBER_ACCESS ||
                node->left->type == NodeType::PTR_MEMBER_ACCESS ||
                node->left->type == NodeType::DEREFERENCE)
            {
                if (isAggregateType(node->left->inferredType))
                {
                    node->isAggregate = true;
                    node->size =
                        node->left->size > 0
                            ? node->left->size
                            : typeSize(node->left->inferredType);
                    node->elementSize = node->size;
                }

                node->inferredType = node->left->inferredType;
                return targetType;
            }

            SymbolInfo symbol = lookupSymbol(node->left->value);

            if (symbol.isAggregate)
            {
                node->isAggregate = true;
                node->size = symbol.objectSize;
                node->elementSize = symbol.objectSize;
            }

            node->inferredType = node->left->inferredType;
            return targetType;
        }

        case NodeType::BINARY_OP:
        {
            Type leftType = evaluateNodeType(node->left);
            Type rightType = evaluateNodeType(node->right);

            if (leftType == Type::UNKNOWN || rightType == Type::UNKNOWN ||
                leftType == Type::TYPE_ERROR || rightType == Type::TYPE_ERROR)
            {
                return Type::TYPE_ERROR;
            }

            if (node->value == "+" || node->value == "-" ||
                node->value == "*" || node->value == "/" ||
                node->value == "%" || node->value == "<<" ||
                node->value == ">>" || node->value == "&" ||
                node->value == "|" || node->value == "^")
            {
                if (!isNumericType(leftType) || !isNumericType(rightType))
                {
                    std::cerr
                        << "Type error: operator '"
                        << node->value
                        << "' cannot be used with "
                        << typeToString(leftType)
                        << " and "
                        << typeToString(rightType)
                        << ".\n";

                    ++errorCount;
                    return Type::TYPE_ERROR;
                }

                bool arithmetic =
                    node->value == "+" || node->value == "-" ||
                    node->value == "*" || node->value == "/";

                if (!arithmetic &&
                    (leftType == Type::FLOAT || leftType == Type::DOUBLE ||
                     rightType == Type::FLOAT || rightType == Type::DOUBLE))
                {
                    std::cerr
                        << "Type error: operator '"
                        << node->value
                        << "' requires integer operands.\n";

                    ++errorCount;
                    return Type::TYPE_ERROR;
                }

                if (arithmetic &&
                    (leftType == Type::DOUBLE || rightType == Type::DOUBLE))
                {
                    node->inferredType = "double";
                    return Type::DOUBLE;
                }

                if (arithmetic &&
                    (leftType == Type::FLOAT || rightType == Type::FLOAT))
                {
                    node->inferredType = "float";
                    return Type::FLOAT;
                }

                node->inferredType = "int";
                return Type::INT;
            }

            std::cerr
                << "Type error: unknown binary operator '"
                << node->value
                << "'.\n";

            ++errorCount;
            return Type::TYPE_ERROR;
        }

        case NodeType::COMPARISON:
        {
            Type leftType = evaluateNodeType(node->left);
            Type rightType = evaluateNodeType(node->right);

            if (leftType == Type::UNKNOWN || rightType == Type::UNKNOWN ||
                leftType == Type::TYPE_ERROR || rightType == Type::TYPE_ERROR)
            {
                return Type::TYPE_ERROR;
            }

            if (node->value == "<" || node->value == "<=" ||
                node->value == ">" || node->value == ">=")
            {
                if (!isNumericType(leftType) || !isNumericType(rightType))
                {
                    std::cerr
                        << "Type error: comparison '"
                        << node->value
                        << "' requires numeric operands, but got "
                        << typeToString(leftType)
                        << " and "
                        << typeToString(rightType)
                        << ".\n";

                    ++errorCount;
                    return Type::TYPE_ERROR;
                }
            }
            else if (node->value == "==" || node->value == "!=")
            {
                bool valid = false;
                if (leftType == rightType)
                {
                    valid = true;
                }
                else if (isNumericType(leftType) && isNumericType(rightType))
                {
                    valid = true;
                }
                else if (isBooleanCompatible(leftType) && isBooleanCompatible(rightType))
                {
                    valid = true;
                }

                if (!valid)
                {
                    std::cerr
                        << "Type error: comparison '"
                        << node->value
                        << "' cannot compare "
                        << typeToString(leftType)
                        << " and "
                        << typeToString(rightType)
                        << ".\n";

                    ++errorCount;
                    return Type::TYPE_ERROR;
                }
            }

            node->inferredType = "bool";
            return Type::BOOL;
        }

        case NodeType::LOGICAL_AND:
        case NodeType::LOGICAL_OR:
        {
            Type leftType = evaluateNodeType(node->left);
            Type rightType = evaluateNodeType(node->right);

            if (leftType == Type::UNKNOWN || rightType == Type::UNKNOWN ||
                leftType == Type::TYPE_ERROR || rightType == Type::TYPE_ERROR)
            {
                return Type::TYPE_ERROR;
            }

            if (!isBooleanCompatible(leftType) || !isBooleanCompatible(rightType))
            {
                std::cerr
                    << "Type error: operands of '"
                    << node->value
                    << "' must be bool or int, but got "
                    << typeToString(leftType)
                    << " and "
                    << typeToString(rightType)
                    << ".\n";

                ++errorCount;
                return Type::TYPE_ERROR;
            }

            node->inferredType = "bool";
            return Type::BOOL;
        }

        case NodeType::LOGICAL_NOT:
        {
            Type operandType = evaluateNodeType(node->left);

            if (operandType == Type::UNKNOWN || operandType == Type::TYPE_ERROR)
            {
                return Type::TYPE_ERROR;
            }

            if (!isBooleanCompatible(operandType))
            {
                std::cerr
                    << "Type error: operand of '!' must be bool or int, but got "
                    << typeToString(operandType)
                    << ".\n";

                ++errorCount;
                return Type::TYPE_ERROR;
            }

            node->inferredType = "bool";
            return Type::BOOL;
        }

        case NodeType::CALL:
        {
            auto functionIt = functionTable.find(node->value);

            // ----------------------------------------------------
            // Indirect call through a function pointer:
            //
            //     fp(1, 2)
            //     (*fp)(1, 2)
            // ----------------------------------------------------
            if (node->value.empty() ||
                (functionIt == functionTable.end() &&
                 !node->value.empty() &&
                 (lookupSymbol(node->value).type == Type::POINTER ||
                  lookupSymbol(node->value).type == Type::UNKNOWN)))
            {
                bool isVariable =
                    !node->value.empty() &&
                    lookupSymbol(node->value).type == Type::POINTER;

                if (!isVariable && !node->left)
                {
                    std::cerr
                        << "Semantic error: function '"
                        << node->value
                        << "' is not declared.\n";

                    ++errorCount;

                    for (ASTNode* argument : node->children)
                    {
                        evaluateNodeType(argument);
                    }

                    return Type::UNKNOWN;
                }

                node->indirectCall = true;

                std::string pointerType;

                if (isVariable)
                {
                    pointerType = lookupSymbol(node->value).typeStr;
                }
                else if (node->left)
                {
                    evaluateNodeType(node->left);
                    pointerType = node->left->inferredType;
                }

                for (ASTNode* argument : node->children)
                {
                    evaluateNodeType(argument);
                }

                std::string returnTypeStr = "int";

                size_t fnPos = pointerType.find("(*)");

                if (fnPos != std::string::npos)
                {
                    returnTypeStr = pointerType.substr(0, fnPos);
                }

                returnTypeStr = resolveTypeName(returnTypeStr);

                node->inferredType = returnTypeStr;

                return stringToType(returnTypeStr);
            }

            if (functionIt == functionTable.end())
            {
                std::cerr
                    << "Semantic error: function '"
                    << node->value
                    << "' is not declared.\n";

                ++errorCount;

                for (ASTNode* argument : node->children)
                {
                    evaluateNodeType(argument);
                }

                return Type::UNKNOWN;
            }

            const FunctionInfo& function = functionIt->second;

            bool validCount =
                node->children.size() == function.parameterTypes.size();

            // Variadic functions accept any number of extra
            // arguments after the named parameters.
            if (function.variadic &&
                node->children.size() >= function.parameterTypes.size())
            {
                validCount = true;
            }

            if (!validCount)
            {
                std::cerr
                    << "Semantic error: function '"
                    << node->value
                    << "' expects "
                    << function.parameterTypes.size()
                    << " argument(s), but "
                    << node->children.size()
                    << " were provided.\n";

                ++errorCount;
            }

            size_t count = std::min(node->children.size(), function.parameterTypes.size());

            for (size_t i = 0; i < count; ++i)
            {
                Type actualType = evaluateNodeType(node->children[i]);
                Type expectedType = function.parameterTypes[i];

                if (!areTypesCompatible(expectedType, actualType))
                {
                    std::cerr
                        << "Type error: function '"
                        << node->value
                        << "' expects "
                        << function.parameterTypeStrings[i]
                        << " for argument "
                        << (i + 1)
                        << ", but got "
                        << typeToString(actualType)
                        << ".\n";

                    ++errorCount;
                }
            }

            for (size_t i = count; i < node->children.size(); ++i)
            {
                evaluateNodeType(node->children[i]);
            }

            node->inferredType = function.returnTypeStr;
            return function.returnType;
        }

        default:
            return Type::UNKNOWN;
    }
}

// ============================================================
// Public evaluateType returning std::string
// ============================================================

std::string SemanticAnalyzer::evaluateType(ASTNode* node)
{
    return typeToString(evaluateNodeType(node));
}