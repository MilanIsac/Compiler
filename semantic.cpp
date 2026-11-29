#include "semantic.h"

#include <iostream>
#include <algorithm>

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
    if (str == "int")    return Type::INT;
    if (str == "bool")   return Type::BOOL;
    if (str == "string") return Type::STRING;
    if (str == "void")   return Type::VOID;
    if (str == "char")   return Type::CHAR;
    if (str == "float")  return Type::FLOAT;
    if (str == "double") return Type::DOUBLE;
    if (!str.empty() && str.back() == '*') return Type::POINTER;
    if (str == "pointer") return Type::POINTER;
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
           type == Type::DOUBLE;
}

// ============================================================
// Boolean compatibility check
// ============================================================

bool SemanticAnalyzer::isBooleanCompatible(Type type)
{
    return type == Type::BOOL ||
           type == Type::INT;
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

    // char -> int promotion
    if (expected == Type::INT && actual == Type::CHAR)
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
    Type pointsTo)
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

    return SymbolInfo{};
}

Type SemanticAnalyzer::lookupVariable(const std::string& name)
{
    return lookupSymbol(name).type;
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

    // 1. Collect all function signatures first (allows mutual recursion)
    collectFunctions(statements);

    // 2. Analyze all top-level statements / function definitions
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

        if (functionTable.find(functionName) != functionTable.end())
        {
            std::cerr
                << "Semantic error: function '"
                << functionName
                << "' is already declared.\n";

            ++errorCount;
            continue;
        }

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

            info.parameterNames.push_back(parameterName);
            info.parameterTypes.push_back(paramType);
            info.parameterTypeStrings.push_back(parameterTypeStr);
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

        case NodeType::VAR_DECL:
        {
            if (!node->left)
            {
                break;
            }

            std::string variableName = node->left->value;
            std::string declaredTypeStr = node->value.empty() ? "int" : node->value;
            Type declaredType = stringToType(declaredTypeStr);
            Type pointsTo = Type::UNKNOWN;
            if (declaredType == Type::POINTER)
            {
                std::string base = declaredTypeStr;
                while (!base.empty() && base.back() == '*')
                    base.pop_back();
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

            declareVariable(variableName, declaredType, false, 0, declaredTypeStr, pointsTo);

            if (node->right)
            {
                Type actualType = evaluateNodeType(node->right);

                if (!areTypesCompatible(declaredType, actualType))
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

            break;
        }

        case NodeType::ARRAY_DECL:
        {
            if (!node->left || !node->right)
                break;

            std::string arrayName = node->left->value;
            Type elementType = stringToType(
                node->value.empty() ? "int" : node->value);

            int size = 0;

            try
            {
                size = std::stoi(node->right->value);
            }
            catch (...)
            {
                size = 0;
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

            if (size <= 0)
            {
                std::cerr
                    << "Semantic error: array '"
                    << arrayName
                    << "' must have a positive size.\n";
                ++errorCount;
                break;
            }

            declareVariable(
                arrayName,
                elementType,
                true,
                size);

            break;
        }

        case NodeType::ASSIGN:
        {
            if (!node->left)
            {
                break;
            }

            // Array element assignment:
            //     arr[i] = value;
            if (node->left->type == NodeType::ARRAY_ACCESS)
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
                        << " to array element of type "
                        << typeToString(elementType)
                        << ".\n";

                    ++errorCount;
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

                break;
            }

            std::string variableName = node->left->value;

            Type variableType = lookupVariable(variableName);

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

            Type actualType = evaluateNodeType(node->right);

            if (!areTypesCompatible(variableType, actualType))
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
            node->inferredType = "int";
            return Type::INT;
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

            if (!info.isArray)
            {
                std::cerr
                    << "Semantic error: '"
                    << node->value
                    << "' is not an array.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            Type indexType =
                evaluateNodeType(node->left);

            if (indexType != Type::INT &&
                indexType != Type::CHAR &&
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

            node->inferredType =
                typeToString(info.type);

            return info.type;
        }

        case NodeType::ADDRESS_OF:
        {
            if (!node->left)
            {
                return Type::TYPE_ERROR;
            }

            if (node->left->type != NodeType::IDENTIFIER &&
                node->left->type != NodeType::ARRAY_ACCESS &&
                node->left->type != NodeType::DEREFERENCE)
            {
                std::cerr << "Semantic error: cannot take address of non-lvalue.\n";
                ++errorCount;
                return Type::TYPE_ERROR;
            }

            Type innerType = evaluateNodeType(node->left);
            node->inferredType = typeToString(innerType) + "*";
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

            Type pointedType = Type::INT;
            if (node->left->type == NodeType::IDENTIFIER)
            {
                SymbolInfo info = lookupSymbol(node->left->value);
                if (info.pointsTo != Type::UNKNOWN)
                {
                    pointedType = info.pointsTo;
                }
            }
            node->inferredType = typeToString(pointedType);
            return pointedType;
        }

        case NodeType::IDENTIFIER:
        {
            Type type = lookupVariable(node->value);

            if (type == Type::UNKNOWN)
            {
                std::cerr
                    << "Semantic error: variable '"
                    << node->value
                    << "' used before declaration!\n";

                ++errorCount;

                node->inferredType = "unknown";
                return Type::UNKNOWN;
            }

            node->inferredType = typeToString(type);
            return type;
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

            if (node->children.size() != function.parameterTypes.size())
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