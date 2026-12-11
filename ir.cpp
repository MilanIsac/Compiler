#include "ir.h"

#include <iostream>

// ============================================================
// Flatten nested initializer lists into their scalar leaves.
// Semantic analysis attached absolute member offsets to each
// leaf, so the IR only has to emit stores.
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
// Width of a memory access (in bytes), encoded in the LOAD /
// STORE instruction metadata.
// ============================================================

static std::string loadWidthForType(const std::string& type)
{
    if (type.find('*') != std::string::npos ||
        type.find("(*)") != std::string::npos)
    {
        return "8";
    }

    if (type.find("long") != std::string::npos ||
        type == "double")
        return "8";

    if (type == "char" || type == "const char" ||
        type.find("char") != std::string::npos)
        return "1";

    if (type.find("short") != std::string::npos)
        return "2";

    return "";
}

static bool isAggregateTypeString(const std::string& type)
{
    if (type.find('*') != std::string::npos)
        return false;

    return type.rfind("struct ", 0) == 0 ||
           type.rfind("union ", 0) == 0;
}

static bool isFunctionPointerTypeString(const std::string& type)
{
    return type.find("(*)") != std::string::npos;
}

// ============================================================
// Size of a scalar object in bytes
// ============================================================

static int scalarObjectSize(const std::string& type)
{
    if (type.find('*') != std::string::npos ||
        type.find("(*)") != std::string::npos)
    {
        return 8;
    }

    if (type.find("char") != std::string::npos)
        return 1;

    if (type.find("short") != std::string::npos)
        return 2;

    if (type.find("long") != std::string::npos ||
        type == "double")
        return 8;

    return 4;
}

// ============================================================
// Floating-point type helpers
// ============================================================

static bool isFloatingTypeString(const std::string& type)
{
    if (type.find('*') != std::string::npos)
        return false;

    return type.find("float") != std::string::npos ||
           type.find("double") != std::string::npos;
}

static bool isDoubleTypeString(const std::string& type)
{
    return isFloatingTypeString(type) &&
           type.find("double") != std::string::npos;
}

// ============================================================
// Common arithmetic type for two numeric operands.
// ============================================================

static std::string commonArithmeticType(
    const std::string& left,
    const std::string& right)
{
    if (isDoubleTypeString(left) || isDoubleTypeString(right))
        return "double";

    if (isFloatingTypeString(left) || isFloatingTypeString(right))
        return "float";

    return "int";
}

// ============================================================
// Serialize a constant initializer list for GLOBAL_DECL.
// ============================================================

static std::string joinConstants(const std::vector<long long>& values)
{
    std::string result;

    for (size_t i = 0; i < values.size(); ++i)
    {
        if (i > 0)
            result += ",";

        result += std::to_string(values[i]);
    }

    return result;
}

// ============================================================
// Serialize a string literal as a byte initializer:
//     offset:1:code,...
// ============================================================

static std::string buildStringInitializer(
    const std::string& value,
    int limit)
{
    std::string result;

    int count = static_cast<int>(value.size() + 1);

    if (limit > 0 && count > limit)
        count = limit;

    for (int i = 0; i < count; ++i)
    {
        if (i > 0)
            result += ",";

        int code = i < static_cast<int>(value.size())
                       ? static_cast<unsigned char>(value[i])
                       : 0;

        result += std::to_string(i);
        result += ":1:";
        result += std::to_string(code);
    }

    return result;
}

// ============================================================
// Serialize a constant initializer with its byte offset and
// field width:  offset:width:value,...
//
// Codegen uses the offsets to account for struct padding and
// nested aggregate layout.
// ============================================================

static std::string joinConstantEntries(ASTNode* node)
{
    std::string result;

    for (size_t i = 0; i < node->constValues.size(); ++i)
    {
        if (i > 0)
            result += ",";

        int offset = i < node->constOffsets.size()
                         ? node->constOffsets[i]
                         : static_cast<int>(i) * 4;

        int width = i < node->constWidths.size()
                        ? node->constWidths[i]
                        : 4;

        if (width <= 0)
            width = 4;

        result += std::to_string(offset);
        result += ":";
        result += std::to_string(width);
        result += ":";
        result += std::to_string(node->constValues[i]);
    }

    return result;
}

// ============================================================
// Constructor
// ============================================================

IRGenerator::IRGenerator()
    : tempCounter(0),
      labelCounter(0),
      stringCounter(0)
{
}

// ============================================================
// Temporary
// ============================================================

std::string IRGenerator::newTemp()
{
    return "t" + std::to_string(++tempCounter);
}

// ============================================================
// Label
// ============================================================

std::string IRGenerator::newLabel()
{
    return "L" + std::to_string(++labelCounter);
}

// ============================================================
// String literal pool
// ============================================================

std::string IRGenerator::stringLabelFor(const std::string& value)
{
    auto existing = stringLabels.find(value);

    if (existing != stringLabels.end())
        return existing->second;

    std::string label = ".LSTR" + std::to_string(++stringCounter);

    stringLabels[value] = label;

    stringDeclarations.push_back({
        IROpcode::STRING_DECL,
        label,
        value,
        std::to_string(static_cast<long long>(value.size() + 1)),
        ""
    });

    return label;
}

// ============================================================
// Insert an explicit numeric conversion if needed.
// ============================================================

std::string IRGenerator::coerceValue(
    const std::string& value,
    const std::string& fromType,
    const std::string& toType)
{
    if (value.empty() || fromType.empty() || toType.empty())
        return value;

    if (fromType == toType)
        return value;

    bool fromFloat = isFloatingTypeString(fromType);
    bool toFloat = isFloatingTypeString(toType);

    // Integer-to-integer conversions need no explicit IR operation.
    if (!fromFloat && !toFloat)
        return value;

    // Pointer <-> floating conversions are not part of normal C
    // source; leave those to the explicit cast path.
    if (fromType.find('*') != std::string::npos ||
        toType.find('*') != std::string::npos)
        return value;

    std::string result = newTemp();

    instructions.push_back({
        IROpcode::CAST,
        result,
        value,
        toType,
        "",
        fromType
    });

    return result;
}

// ============================================================
// Generate expression
// ============================================================

std::string IRGenerator::generateExpression(ASTNode* node)
{
    if (!node)
    {
        return "";
    }

    // An array used as a value decays to a pointer to its first
    // element.
    if (node->type == NodeType::IDENTIFIER &&
        !node->dims.empty())
    {
        std::string result = newTemp();

        instructions.push_back({
            IROpcode::ADDRESS,
            result,
            node->value,
            "0",
            ""
        });

        return result;
    }

    // Simple values
    if (node->type == NodeType::NUMBER ||
        node->type == NodeType::IDENTIFIER)
    {
        return node->value;
    }

    if (node->type == NodeType::STRING_LITERAL)
    {
        return stringLabelFor(node->value);
    }

    if (node->type == NodeType::BOOL_LITERAL)
    {
        return (node->value == "true" || node->value == "1") ? "1" : "0";
    }

    // --------------------------------------------------------
    // Function name used as a value (function pointer).
    // --------------------------------------------------------
    if (node->type == NodeType::FUNCTION_REF)
    {
        std::string result = newTemp();

        instructions.push_back({
            IROpcode::FUNC_ADDR,
            result,
            node->value,
            "",
            ""
        });

        return result;
    }

    // --------------------------------------------------------
    // sizeof: fully resolved by the semantic analyzer.
    // --------------------------------------------------------
    if (node->type == NodeType::SIZEOF)
    {
        return std::to_string(node->size > 0 ? node->size : 4);
    }

    // --------------------------------------------------------
    // Cast: (type) expression
    // --------------------------------------------------------
    if (node->type == NodeType::CAST)
    {
        std::string targetType =
            node->inferredType.empty() ? node->value : node->inferredType;

        bool targetFloating =
            isFloatingTypeString(targetType);

        // Numeric literal casts are folded immediately when the
        // target is an integer type.  This also converts
        // floating-point literals such as (int)3.7.
        if (!targetFloating &&
            node->left && node->left->type == NodeType::NUMBER &&
            targetType.find('*') == std::string::npos)
        {
            try
            {
                double number = std::stod(node->left->value);
                return std::to_string(static_cast<long long>(number));
            }
            catch (...)
            {
                return node->left->value;
            }
        }

        std::string sourceType =
            node->left && !node->left->inferredType.empty()
                ? node->left->inferredType
                : "int";

        std::string value = generateExpression(node->left);
        std::string result = newTemp();

        instructions.push_back({
            IROpcode::CAST,
            result,
            value,
            targetType,
            "",
            sourceType
        });

        return result;
    }

    // --------------------------------------------------------
    // Array access (one or more dimensions)
    // --------------------------------------------------------
    if (node->type == NodeType::ARRAY_ACCESS)
    {
        int indexCount = node->left ? 1 : 0;
        indexCount += static_cast<int>(node->children.size());

        // A partially indexed multi-dimensional array decays to
        // the address of the selected sub-array.
        if (!node->dims.empty() &&
            indexCount < static_cast<int>(node->dims.size()))
        {
            return generateLValueAddress(node);
        }

        std::string address = generateLValueAddress(node);

        std::string value = newTemp();

        instructions.push_back({
            IROpcode::LOAD,
            value,
            address,
            loadWidthForType(node->inferredType),
            ""
        });

        return value;
    }

    // --------------------------------------------------------
    // Struct / union member access
    // --------------------------------------------------------
    if (node->type == NodeType::MEMBER_ACCESS ||
        node->type == NodeType::PTR_MEMBER_ACCESS)
    {
        // An array member used as a value decays to its address.
        if (!node->dims.empty())
        {
            return generateLValueAddress(node);
        }

        std::string address = generateLValueAddress(node);

        std::string value = newTemp();

        instructions.push_back({
            IROpcode::LOAD,
            value,
            address,
            loadWidthForType(node->memberType.empty()
                                 ? node->inferredType
                                 : node->memberType),
            ""
        });

        return value;
    }

    // --------------------------------------------------------
    // Address-of: &x, &arr[i], &s.field
    // --------------------------------------------------------
    if (node->type == NodeType::ADDRESS_OF)
    {
        if (!node->left)
            return "";

        // &function is simply the function address.
        if (node->left->type == NodeType::FUNCTION_REF)
        {
            return generateExpression(node->left);
        }

        return generateLValueAddress(node->left);
    }

    // --------------------------------------------------------
    // Dereference: *p
    // --------------------------------------------------------
    if (node->type == NodeType::DEREFERENCE)
    {
        // Dereferencing a function pointer yields the function
        // address itself; no memory load must be emitted.
        if (node->inferredType.find("(*)") != std::string::npos)
        {
            return generateExpression(node->left);
        }

        std::string ptr = generateExpression(node->left);
        std::string val = newTemp();
        instructions.push_back({
            IROpcode::LOAD,
            val,
            ptr,
            loadWidthForType(node->inferredType),
            ""
        });
        return val;
    }

    if (node->type == NodeType::BINARY_OP)
    {
        std::string left =
            generateExpression(node->left);

        std::string right =
            generateExpression(node->right);

        std::string resultType =
            node->inferredType.empty()
                ? "int"
                : node->inferredType;

        if (isFloatingTypeString(resultType))
        {
            left = coerceValue(
                left,
                node->left ? node->left->inferredType : "int",
                resultType);

            right = coerceValue(
                right,
                node->right ? node->right->inferredType : "int",
                resultType);
        }

        std::string temp = newTemp();

        IROpcode opcode;

        if (node->value == "+")
            opcode = IROpcode::ADD;
        else if (node->value == "-")
            opcode = IROpcode::SUB;
        else if (node->value == "*")
            opcode = IROpcode::MUL;
        else if (node->value == "/")
            opcode = IROpcode::DIV;
        else if (node->value == "%")
            opcode = IROpcode::MOD;
        else if (node->value == "&")
            opcode = IROpcode::BIT_AND;
        else if (node->value == "|")
            opcode = IROpcode::BIT_OR;
        else if (node->value == "^")
            opcode = IROpcode::BIT_XOR;
        else if (node->value == "<<")
            opcode = IROpcode::SHL;
        else if (node->value == ">>")
            opcode = IROpcode::SHR;
        else
            opcode = IROpcode::ADD;

        instructions.push_back({
            opcode,
            temp,
            left,
            right,
            "",
            resultType
        });

        return temp;
    }

    // --------------------------------------------------------
    // Comparison / logical expression
    // --------------------------------------------------------

    if (node->type == NodeType::COMPARISON ||
        node->type == NodeType::LOGICAL_AND ||
        node->type == NodeType::LOGICAL_OR ||
        node->type == NodeType::LOGICAL_NOT)
    {
        std::string result = newTemp();

        std::string trueLabel = newLabel();
        std::string falseLabel = newLabel();
        std::string endLabel = newLabel();

        generateCondition(
            node,
            trueLabel,
            falseLabel
        );

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            trueLabel
        });

        instructions.push_back({
            IROpcode::ASSIGN,
            result,
            "1",
            "",
            ""
        });

        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            endLabel
        });

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            falseLabel
        });

        instructions.push_back({
            IROpcode::ASSIGN,
            result,
            "0",
            "",
            ""
        });

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            endLabel
        });

        return result;
    }

    // --------------------------------------------------------
    // Conditional (ternary) expression:  cond ? a : b
    // --------------------------------------------------------
    if (node->type == NodeType::TERNARY)
    {
        std::string result = newTemp();

        std::string trueLabel = newLabel();
        std::string falseLabel = newLabel();
        std::string endLabel = newLabel();

        std::string resultType =
            node->inferredType.empty() ? "int" : node->inferredType;

        generateCondition(node->left, trueLabel, falseLabel);

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            trueLabel
        });

        std::string trueValue =
            node->right ? generateExpression(node->right) : "0";

        trueValue = coerceValue(
            trueValue,
            node->right ? node->right->inferredType : "int",
            resultType);

        instructions.push_back({
            IROpcode::ASSIGN,
            result,
            trueValue,
            "",
            "",
            resultType
        });

        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            endLabel
        });

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            falseLabel
        });

        std::string falseValue =
            node->third ? generateExpression(node->third) : "0";

        falseValue = coerceValue(
            falseValue,
            node->third ? node->third->inferredType : "int",
            resultType);

        instructions.push_back({
            IROpcode::ASSIGN,
            result,
            falseValue,
            "",
            "",
            resultType
        });

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            endLabel
        });

        return result;
    }

    // --------------------------------------------------------
    // Comma expression: evaluate the left operand for its side
    // effects, then yield the right operand.
    // --------------------------------------------------------
    if (node->type == NodeType::COMMA)
    {
        generateExpression(node->left);
        return generateExpression(node->right);
    }

    // --------------------------------------------------------
    // Assignment used as a value inside another expression.
    //
    // Statement-level assignments are handled by generate();
    // this covers (x = 1) + 2, c ? (x = 1) : (x = 2), and
    // (x = 1, x + 1).
    // --------------------------------------------------------
    if (node->type == NodeType::ASSIGN)
    {
        if (!node->left)
        {
            return "0";
        }

        // Whole-object copy.
        if (node->isAggregate && node->right)
        {
            int size = node->size > 0 ? node->size : 4;

            std::string destination =
                generateLValueAddress(node->left);

            std::string source =
                generateLValueAddress(node->right);

            if (!destination.empty() && !source.empty())
            {
                instructions.push_back({
                    IROpcode::COPY_OBJECT,
                    destination,
                    source,
                    std::to_string(size),
                    "ptr"
                });
            }

            return node->left->value;
        }

        // Array element / struct member / dereference store.
        if (node->left->type == NodeType::ARRAY_ACCESS ||
            node->left->type == NodeType::MEMBER_ACCESS ||
            node->left->type == NodeType::PTR_MEMBER_ACCESS ||
            node->left->type == NodeType::DEREFERENCE)
        {
            std::string value =
                node->right ? generateExpression(node->right) : "0";

            std::string address =
                generateLValueAddress(node->left);

            std::string widthType =
                !node->left->memberType.empty()
                    ? node->left->memberType
                    : node->left->inferredType;

            if (node->right)
            {
                value = coerceValue(
                    value,
                    node->right->inferredType,
                    widthType);
            }

            instructions.push_back({
                IROpcode::STORE,
                "",
                address,
                value,
                loadWidthForType(widthType)
            });

            return value;
        }

        std::string value =
            node->right ? generateExpression(node->right) : "0";

        std::string targetType =
            node->left->inferredType.empty()
                ? "int"
                : node->left->inferredType;

        if (node->right)
        {
            value = coerceValue(
                value,
                node->right->inferredType,
                targetType);
        }

        instructions.push_back({
            IROpcode::ASSIGN,
            node->left->value,
            value,
            "",
            "",
            targetType
        });

        return value;
    }

    // ============================================================
    // FUNCTION CALL
    // ============================================================

    if (node->type == NodeType::CALL)
    {
        for (ASTNode* argument : node->children)
        {
            std::string value = generateExpression(argument);

            std::string argumentType =
                argument && !argument->inferredType.empty()
                    ? argument->inferredType
                    : "int";

            instructions.push_back({
                IROpcode::ARG,
                "",
                value,
                "",
                "",
                argumentType
            });
        }

        std::string result = newTemp();
        std::string resultType =
            node->inferredType.empty() ? "int" : node->inferredType;

        if (node->indirectCall)
        {
            std::string callee;

            if (!node->value.empty())
            {
                callee = node->value;
            }
            else if (node->left)
            {
                callee = generateExpression(node->left);
            }

            instructions.push_back({
                IROpcode::CALL_INDIRECT,
                result,
                std::to_string(node->children.size()),
                callee,
                "",
                resultType
            });
        }
        else
        {
            instructions.push_back({
                IROpcode::CALL,
                result,
                std::to_string(node->children.size()),
                "",
                node->value,
                resultType
            });
        }

        return result;
    }

    return "";
}

// ============================================================
// Compute the address of an lvalue
// ============================================================

std::string IRGenerator::generateLValueAddress(ASTNode* node)
{
    if (!node)
        return "";

    // --------------------------------------------------------
    // Simple variable: &x
    // --------------------------------------------------------
    if (node->type == NodeType::IDENTIFIER)
    {
        std::string address = newTemp();

        instructions.push_back({
            IROpcode::ADDRESS,
            address,
            node->value,
            "0",
            ""
        });

        return address;
    }

    // --------------------------------------------------------
    // Array element: a[i], matrix[i][j], p[i]
    // --------------------------------------------------------
    if (node->type == NodeType::ARRAY_ACCESS)
    {
        std::string base;

        if (!node->value.empty())
        {
            if (node->throughPointer)
            {
                base = node->value;
            }
            else
            {
                base = newTemp();

                instructions.push_back({
                    IROpcode::ADDRESS,
                    base,
                    node->value,
                    "0",
                    ""
                });
            }
        }
        else if (node->third)
        {
            base = generateExpression(node->third);
        }

        std::vector<ASTNode*> indices;

        if (node->left)
        {
            indices.push_back(node->left);
        }

        for (ASTNode* index : node->children)
        {
            indices.push_back(index);
        }

        int elementSize =
            node->elementSize > 0 ? node->elementSize : 4;

        std::string offset = "0";

        for (size_t i = 0; i < indices.size(); ++i)
        {
            int stride = elementSize;

            // Stride for an N-dimensional array is the product of
            // all following dimensions times the element size.
            if (i + 1 < node->dims.size())
            {
                stride = elementSize;

                for (size_t j = i + 1; j < node->dims.size(); ++j)
                {
                    stride *= node->dims[j];
                }
            }

            std::string index = generateExpression(indices[i]);

            std::string term = index;

            if (stride != 1)
            {
                term = newTemp();

                instructions.push_back({
                    IROpcode::MUL,
                    term,
                    index,
                    std::to_string(stride),
                    ""
                });
            }

            if (offset == "0")
            {
                offset = term;
            }
            else
            {
                std::string sum = newTemp();

                instructions.push_back({
                    IROpcode::ADD,
                    sum,
                    offset,
                    term,
                    ""
                });

                offset = sum;
            }
        }

        std::string address = newTemp();

        instructions.push_back({
            IROpcode::PTR_ADDRESS,
            address,
            base,
            offset,
            ""
        });

        return address;
    }

    // --------------------------------------------------------
    // Member access: s.field
    // --------------------------------------------------------
    if (node->type == NodeType::MEMBER_ACCESS)
    {
        std::string baseAddress = generateLValueAddress(node->left);

        std::string address = newTemp();

        instructions.push_back({
            IROpcode::PTR_ADDRESS,
            address,
            baseAddress,
            std::to_string(node->memberOffset),
            ""
        });

        return address;
    }

    // --------------------------------------------------------
    // Member access through a pointer: p->field
    // --------------------------------------------------------
    if (node->type == NodeType::PTR_MEMBER_ACCESS)
    {
        std::string basePointer = generateExpression(node->left);

        std::string address = newTemp();

        instructions.push_back({
            IROpcode::PTR_ADDRESS,
            address,
            basePointer,
            std::to_string(node->memberOffset),
            ""
        });

        return address;
    }

    // --------------------------------------------------------
    // Dereference: *p is already an address.
    // --------------------------------------------------------
    if (node->type == NodeType::DEREFERENCE)
    {
        return generateExpression(node->left);
    }

    return "";
}

// ============================================================
// Generate an array initializer
// ============================================================

void IRGenerator::generateArrayInitializer(
    ASTNode* node,
    const std::string& baseName,
    int elementSize)
{
    if (!node || node->type != NodeType::INIT_LIST)
        return;

    std::vector<ASTNode*> leaves;
    collectInitializerLeaves(node, leaves);

    int index = 0;

    for (ASTNode* value : leaves)
    {
        if (!value)
            continue;

        std::string expression = generateExpression(value);

        std::string targetType =
            value->memberType.empty()
                ? value->inferredType
                : value->memberType;

        expression = coerceValue(
            expression,
            value->inferredType,
            targetType);

        int offset = value->memberType.empty()
                         ? index * elementSize
                         : value->memberOffset;

        std::string address = newTemp();

        instructions.push_back({
            IROpcode::ADDRESS,
            address,
            baseName,
            std::to_string(offset),
            ""
        });

        instructions.push_back({
            IROpcode::STORE,
            "",
            address,
            expression,
            loadWidthForType(targetType)
        });

        ++index;
    }
}

// ============================================================
// Generate a struct / union initializer
//
// The semantic analyzer attached the field offset and type to
// every initializer element.
// ============================================================

void IRGenerator::generateStructInitializer(
    ASTNode* node,
    const std::string& baseName)
{
    if (!node || node->type != NodeType::INIT_LIST)
        return;

    std::vector<ASTNode*> leaves;
    collectInitializerLeaves(node, leaves);

    for (ASTNode* value : leaves)
    {
        if (!value)
            continue;

        std::string expression = generateExpression(value);

        std::string targetType =
            value->memberType.empty()
                ? value->inferredType
                : value->memberType;

        expression = coerceValue(
            expression,
            value->inferredType,
            targetType);

        std::string address = newTemp();

        instructions.push_back({
            IROpcode::ADDRESS,
            address,
            baseName,
            std::to_string(value->memberOffset),
            ""
        });

        instructions.push_back({
            IROpcode::STORE,
            "",
            address,
            expression,
            loadWidthForType(targetType)
        });
    }
}

// ============================================================
// Generate condition
// ============================================================

void IRGenerator::generateCondition(
    ASTNode* node,
    const std::string& trueLabel,
    const std::string& falseLabel
)
{
    if (!node)
    {
        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            falseLabel
        });

        return;
    }

    // --------------------------------------------------------
    // Comparison
    // --------------------------------------------------------

    if (node->type == NodeType::COMPARISON)
    {
        std::string left =
            generateExpression(node->left);

        std::string right =
            generateExpression(node->right);

        std::string operandType =
            commonArithmeticType(
                node->left ? node->left->inferredType : "int",
                node->right ? node->right->inferredType : "int");

        if (isFloatingTypeString(operandType))
        {
            left = coerceValue(
                left,
                node->left ? node->left->inferredType : "int",
                operandType);

            right = coerceValue(
                right,
                node->right ? node->right->inferredType : "int",
                operandType);
        }

        IROpcode opcode;

        if (node->value == "==")
            opcode = IROpcode::JUMP_IF_EQ;
        else if (node->value == "!=")
            opcode = IROpcode::JUMP_IF_NE;
        else if (node->value == "<")
            opcode = IROpcode::JUMP_IF_LT;
        else if (node->value == "<=")
            opcode = IROpcode::JUMP_IF_LE;
        else if (node->value == ">")
            opcode = IROpcode::JUMP_IF_GT;
        else
            opcode = IROpcode::JUMP_IF_GE;

        instructions.push_back({
            opcode,
            "",
            left,
            right,
            trueLabel,
            operandType
        });

        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            falseLabel
        });

        return;
    }

    // --------------------------------------------------------
    // Logical AND
    // --------------------------------------------------------

    if (node->type == NodeType::LOGICAL_AND)
    {
        std::string rightLabel = newLabel();

        generateCondition(
            node->left,
            rightLabel,
            falseLabel
        );

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            rightLabel
        });

        generateCondition(
            node->right,
            trueLabel,
            falseLabel
        );

        return;
    }

    // --------------------------------------------------------
    // Logical OR
    // --------------------------------------------------------

    if (node->type == NodeType::LOGICAL_OR)
    {
        std::string rightLabel = newLabel();

        generateCondition(
            node->left,
            trueLabel,
            rightLabel
        );

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            rightLabel
        });

        generateCondition(
            node->right,
            trueLabel,
            falseLabel
        );

        return;
    }

    // --------------------------------------------------------
    // Logical NOT
    // --------------------------------------------------------

    if (node->type == NodeType::LOGICAL_NOT)
    {
        generateCondition(
            node->left,
            falseLabel,
            trueLabel
        );

        return;
    }

    // --------------------------------------------------------
    // Normal expression as truth value
    // --------------------------------------------------------

    std::string value =
        generateExpression(node);

    instructions.push_back({
        IROpcode::JUMP_IF_FALSE,
        "",
        value,
        "",
        falseLabel,
        node->inferredType
    });

    instructions.push_back({
        IROpcode::JUMP,
        "",
        "",
        "",
        trueLabel
    });
}

// ============================================================
// Generate one AST node
// ============================================================

void IRGenerator::generate(ASTNode* node)
{
    if (!node)
    {
        return;
    }

    // ========================================================
    // FUNCTION
    // ========================================================

    if (node->type == NodeType::FUNCTION)
    {
        // A prototype / forward declaration has no body and
        // produces no code.
        if (!node->left)
            return;

        currentFuncName = node->value;
        /*
            AST representation:

            FUNCTION
              value       = function name
              fourth      = return type
              children    = parameters
              left        = body BLOCK

            Parameter representation:

              parameter->value       = parameter name
              parameter->fourth      = parameter type
        */

        std::string functionName = node->value;

        std::string returnType = "void";

        if (node->fourth)
        {
            returnType = node->fourth->value;
        }

        currentReturnType = returnType;

        // ----------------------------------------------------
        // Function begin
        // ----------------------------------------------------

        instructions.push_back({
            IROpcode::FUNCTION_BEGIN,
            functionName,
            returnType,
            "",
            ""
        });

        // ----------------------------------------------------
        // Parameters
        // ----------------------------------------------------

        for (ASTNode* parameter : node->children)
        {
            if (!parameter)
            {
                continue;
            }

            std::string parameterName =
                parameter->value;

            std::string parameterType = "int";

            if (parameter->fourth)
            {
                parameterType =
                    parameter->fourth->value;
            }

            instructions.push_back({
                IROpcode::PARAM,
                parameterName,
                parameterType,
                "",
                ""
            });
        }

        // ----------------------------------------------------
        // Function body
        // ----------------------------------------------------

        if (node->left)
        {
            generate(node->left);
        }

        // ----------------------------------------------------
        // Function end
        // ----------------------------------------------------

        instructions.push_back({
            IROpcode::FUNCTION_END,
            functionName,
            "",
            "",
            ""
        });

        return;
    }

    // ========================================================
    // Type definitions produce no code, but declarations that
    // accompany them (struct P { ... } p;) must be generated.
    // ========================================================

    if (node->type == NodeType::STRUCT_DECL ||
        node->type == NodeType::UNION_DECL ||
        node->type == NodeType::ENUM_DECL ||
        node->type == NodeType::TYPEDEF_DECL)
    {
        if (node->left)
            generate(node->left);

        return;
    }

    // ========================================================
    // Array declaration
    // ========================================================

    if (node->type == NodeType::ARRAY_DECL)
    {
        if (!node->left)
            return;

        int total = 1;

        if (!node->dims.empty())
        {
            total = 1;

            for (int dimension : node->dims)
                total *= dimension;
        }
        else if (node->right)
        {
            try
            {
                total = std::stoi(node->right->value);
            }
            catch (...)
            {
                total = 0;
            }
        }

        if (total <= 0)
            return;

        // ----------------------------------------------------
        // File-scope array: emit static storage.
        // ----------------------------------------------------
        if (node->isGlobal)
        {
            // A pure 'extern' declaration has no storage of its
            // own; the definition lives in another translation unit.
            if (node->isExtern && !node->third)
            {
                instructions.push_back({
                    IROpcode::GLOBAL_DECL,
                    node->left->value,
                    node->value,
                    "0",
                    ""
                });

                return;
            }

            int size = node->size > 0
                           ? node->size
                           : total * scalarObjectSize(node->value);

            std::string initializer;

            if (node->third &&
                node->third->type == NodeType::INIT_LIST &&
                node->third->children.size() == 1 &&
                node->third->children[0] &&
                node->third->children[0]->type ==
                    NodeType::STRING_LITERAL &&
                (node->elementSize == 1 ||
                 node->value.find("char") != std::string::npos))
            {
                initializer = buildStringInitializer(
                    node->third->children[0]->value,
                    size);
            }
            else if (node->hasConstValues)
                initializer = joinConstantEntries(node);

            instructions.push_back({
                IROpcode::GLOBAL_DECL,
                node->left->value,
                node->value,
                std::to_string(size),
                initializer
            });

            return;
        }

        // ARRAY_DECL reserves storage in 4-byte units.  Use the
        // full byte size so arrays of structs or chars are sized
        // correctly.
        int units = node->size > 0
                        ? (node->size + 3) / 4
                        : total;

        instructions.push_back({
            IROpcode::ARRAY_DECL,
            node->left->value,
            std::to_string(units),
            "",
            ""
        });

        if (node->third && node->third->type == NodeType::INIT_LIST)
        {
            int elementSize =
                node->elementSize > 0 ? node->elementSize : 4;

            bool stringInitializer =
                node->third->children.size() == 1 &&
                node->third->children[0] &&
                node->third->children[0]->type ==
                    NodeType::STRING_LITERAL &&
                elementSize == 1;

            if (stringInitializer)
            {
                const std::string& text =
                    node->third->children[0]->value;

                int count = static_cast<int>(text.size() + 1);

                if (count > total)
                    count = total;

                for (int i = 0; i < count; ++i)
                {
                    int code = i < static_cast<int>(text.size())
                                   ? static_cast<unsigned char>(text[i])
                                   : 0;

                    std::string address = newTemp();

                    instructions.push_back({
                        IROpcode::ADDRESS,
                        address,
                        node->left->value,
                        std::to_string(i),
                        ""
                    });

                    instructions.push_back({
                        IROpcode::STORE,
                        "",
                        address,
                        std::to_string(code),
                        "1"
                    });
                }
            }
            else
            {
                generateArrayInitializer(
                    node->third,
                    node->left->value,
                    elementSize);
            }
        }

        return;
    }

    // ========================================================
    // Variable declaration
    // ========================================================

    if (node->type == NodeType::VAR_DECL)
    {
        if (!node->left)
            return;

        std::string name = node->left->value;
        std::string typeStr = node->value;

        // ----------------------------------------------------
        // File-scope variable: emit static storage.
        // ----------------------------------------------------
        if (node->isGlobal)
        {
            // A pure 'extern' declaration has no storage of its
            // own; the definition lives in another translation unit.
            if (node->isExtern && !node->right && !node->third)
            {
                instructions.push_back({
                    IROpcode::GLOBAL_DECL,
                    name,
                    typeStr,
                    "0",
                    ""
                });

                return;
            }

            int size = node->size > 0
                           ? node->size
                           : scalarObjectSize(typeStr);

            std::string initializer;

            if (node->right &&
                node->right->type == NodeType::STRING_LITERAL &&
                typeStr.find('*') != std::string::npos)
            {
                initializer = stringLabelFor(node->right->value);
            }
            else if (node->hasConstValues)
                initializer = joinConstantEntries(node);
            else if (node->hasConstValue)
                initializer = std::to_string(node->constValue);

            instructions.push_back({
                IROpcode::GLOBAL_DECL,
                name,
                typeStr,
                std::to_string(size),
                initializer
            });

            return;
        }

        // ----------------------------------------------------
        // Struct / union variable: reserve object storage and
        // initialize its fields.
        // ----------------------------------------------------
        if (isAggregateTypeString(typeStr))
        {
            int size = node->size > 0 ? node->size : 4;

            instructions.push_back({
                IROpcode::ALLOC,
                name,
                std::to_string(size),
                "",
                ""
            });

            if (node->third && node->third->type == NodeType::INIT_LIST)
            {
                generateStructInitializer(node->third, name);
            }
            else if (node->right)
            {
                std::string source = generateExpression(node->right);

                instructions.push_back({
                    IROpcode::COPY_OBJECT,
                    name,
                    source,
                    std::to_string(size),
                    ""
                });
            }

            return;
        }

        // ----------------------------------------------------
        // Function pointer variable.
        // ----------------------------------------------------
        if (isFunctionPointerTypeString(typeStr))
        {
            if (node->right)
            {
                std::string value = generateExpression(node->right);

                instructions.push_back({
                    IROpcode::ASSIGN,
                    name,
                    value,
                    "",
                    ""
                });
            }

            return;
        }

        if (!node->right)
            return;

        std::string value =
            generateExpression(node->right);

        value = coerceValue(
            value,
            node->right->inferredType,
            typeStr);

        instructions.push_back({
            IROpcode::ASSIGN,
            name,
            value,
            "",
            "",
            typeStr
        });

        return;
    }

    // ========================================================
    // Assignment
    // ========================================================

    if (node->type == NodeType::ASSIGN)
    {
        if (!node->left)
            return;

        // ----------------------------------------------------
        // Whole struct / union assignment through any lvalue:
        //
        //     a = b;
        //     s.inner = t;
        //     arr[i] = s;
        //     *p = s;
        // ----------------------------------------------------
        if (node->isAggregate && node->right)
        {
            int size = node->size > 0 ? node->size : 4;

            std::string destination =
                generateLValueAddress(node->left);

            std::string source =
                generateLValueAddress(node->right);

            if (!destination.empty() && !source.empty())
            {
                instructions.push_back({
                    IROpcode::COPY_OBJECT,
                    destination,
                    source,
                    std::to_string(size),
                    "ptr"
                });

                return;
            }
        }

        // ----------------------------------------------------
        // Array element / struct member assignment.
        // ----------------------------------------------------
        if (node->left->type == NodeType::ARRAY_ACCESS ||
            node->left->type == NodeType::MEMBER_ACCESS ||
            node->left->type == NodeType::PTR_MEMBER_ACCESS ||
            node->left->type == NodeType::DEREFERENCE)
        {
            std::string value =
                node->right ? generateExpression(node->right) : "0";

            std::string address = generateLValueAddress(node->left);

            std::string widthType =
                !node->left->memberType.empty()
                    ? node->left->memberType
                    : node->left->inferredType;

            if (node->right)
            {
                value = coerceValue(
                    value,
                    node->right->inferredType,
                    widthType);
            }

            instructions.push_back({
                IROpcode::STORE,
                "",
                address,
                value,
                loadWidthForType(widthType)
            });

            return;
        }

        std::string value =
            node->right ? generateExpression(node->right) : "0";

        std::string targetType =
            node->left->inferredType.empty()
                ? "int"
                : node->left->inferredType;

        if (node->right)
        {
            value = coerceValue(
                value,
                node->right->inferredType,
                targetType);
        }

        instructions.push_back({
            IROpcode::ASSIGN,
            node->left->value,
            value,
            "",
            "",
            targetType
        });

        return;
    }

    // ========================================================
    // Return
    // ========================================================

    if (node->type == NodeType::RETURN)
    {
        std::string value =
            node->left
                ? generateExpression(node->left)
                : "0";

        if (node->left && !currentReturnType.empty())
        {
            value = coerceValue(
                value,
                node->left->inferredType,
                currentReturnType);
        }

        instructions.push_back({
            IROpcode::RETURN,
            "",
            value,
            "",
            "",
            currentReturnType
        });

        return;
    }

    // ========================================================
    // Block
    // ========================================================

    if (node->type == NodeType::BLOCK)
    {
        for (ASTNode* child : node->children)
        {
            generate(child);
        }

        return;
    }

    // ========================================================
    // IF
    // ========================================================

    if (node->type == NodeType::IF)
    {
        std::string thenLabel = newLabel();
        std::string endLabel = newLabel();

        if (node->third)
        {
            std::string elseLabel = newLabel();

            generateCondition(
                node->left,
                thenLabel,
                elseLabel
            );

            instructions.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                thenLabel
            });

            generate(node->right);

            instructions.push_back({
                IROpcode::JUMP,
                "",
                "",
                "",
                endLabel
            });

            instructions.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                elseLabel
            });

            generate(node->third);

            instructions.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                endLabel
            });
        }
        else
        {
            generateCondition(
                node->left,
                thenLabel,
                endLabel
            );

            instructions.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                thenLabel
            });

            generate(node->right);

            instructions.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                endLabel
            });
        }

        return;
    }

    // ========================================================
    // WHILE
    // ========================================================

    if (node->type == NodeType::WHILE)
    {
        std::string startLabel = newLabel();
        std::string bodyLabel = newLabel();
        std::string updateLabel = newLabel();
        std::string endLabel = newLabel();

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            startLabel
        });

        generateCondition(
            node->left,
            bodyLabel,
            endLabel
        );

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            bodyLabel
        });

        breakLabels.push_back(endLabel);
        continueLabels.push_back(startLabel);
        generate(node->right);
        breakLabels.pop_back();
        continueLabels.pop_back();

        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            startLabel
        });

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            endLabel
        });

        return;
    }

    if (node->type == NodeType::DO_WHILE)
    {
        std::string bodyLabel = newLabel();
        std::string condLabel = newLabel();
        std::string endLabel = newLabel();

        instructions.push_back({IROpcode::LABEL, "", "", "", bodyLabel});

        breakLabels.push_back(endLabel);
        continueLabels.push_back(condLabel);
        generate(node->right);
        breakLabels.pop_back();
        continueLabels.pop_back();

        instructions.push_back({IROpcode::LABEL, "", "", "", condLabel});
        generateCondition(node->left, bodyLabel, endLabel);
        instructions.push_back({IROpcode::LABEL, "", "", "", endLabel});
        return;
    }

    if (node->type == NodeType::BREAK)
    {
        if (!breakLabels.empty())
        {
            instructions.push_back({IROpcode::JUMP, "", "", "", breakLabels.back()});
        }
        return;
    }

    if (node->type == NodeType::CONTINUE)
    {
        if (!continueLabels.empty())
        {
            instructions.push_back({IROpcode::JUMP, "", "", "", continueLabels.back()});
        }
        return;
    }

    if (node->type == NodeType::GOTO)
    {
        instructions.push_back({IROpcode::JUMP, "", "", "", currentFuncName + "_user_" + node->value});
        return;
    }

    if (node->type == NodeType::LABEL_STMT)
    {
        instructions.push_back({IROpcode::LABEL, "", "", "", currentFuncName + "_user_" + node->value});
        return;
    }

    if (node->type == NodeType::SWITCH)
    {
        std::string scrutinee = generateExpression(node->left);
        std::string endLabel = newLabel();
        std::string defaultLabel = "";
        std::vector<std::string> caseLabels;

        for (ASTNode* child : node->children)
        {
            if (!child) continue;
            if (child->type == NodeType::CASE)
            {
                std::string lbl = newLabel();
                caseLabels.push_back(lbl);
                std::string caseVal = generateExpression(child->left);
                instructions.push_back({IROpcode::JUMP_IF_EQ, "", scrutinee, caseVal, lbl});
            }
            else if (child->type == NodeType::DEFAULT)
            {
                defaultLabel = newLabel();
            }
        }

        instructions.push_back({IROpcode::JUMP, "", "", "", defaultLabel.empty() ? endLabel : defaultLabel});

        breakLabels.push_back(endLabel);
        size_t caseIdx = 0;
        for (ASTNode* child : node->children)
        {
            if (!child) continue;
            if (child->type == NodeType::CASE)
            {
                instructions.push_back({IROpcode::LABEL, "", "", "", caseLabels[caseIdx++]});
            }
            else if (child->type == NodeType::DEFAULT)
            {
                instructions.push_back({IROpcode::LABEL, "", "", "", defaultLabel});
            }
            for (ASTNode* stmt : child->children)
            {
                generate(stmt);
            }
        }
        breakLabels.pop_back();

        instructions.push_back({IROpcode::LABEL, "", "", "", endLabel});
        return;
    }

    // ========================================================
    // FOR
    // ========================================================

    if (node->type == NodeType::FOR)
    {
        std::string startLabel = newLabel();
        std::string bodyLabel = newLabel();
        std::string updateLabel = newLabel();
        std::string endLabel = newLabel();

        // Initialization
        if (node->left)
        {
            generate(node->left);
        }

        // Start
        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            startLabel
        });

        // Condition
        if (node->right)
        {
            generateCondition(
                node->right,
                bodyLabel,
                endLabel
            );
        }

        // Body
        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            bodyLabel
        });

        if (node->fourth)
        {
            breakLabels.push_back(endLabel);
            continueLabels.push_back(updateLabel);
            generate(node->fourth);
            breakLabels.pop_back();
            continueLabels.pop_back();
        }

        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            updateLabel
        });

        // Update
        if (node->third)
        {
            generate(node->third);
        }

        // Back to start
        instructions.push_back({
            IROpcode::JUMP,
            "",
            "",
            "",
            startLabel
        });

        // End
        instructions.push_back({
            IROpcode::LABEL,
            "",
            "",
            "",
            endLabel
        });

        return;
    }

    // ========================================================
    // Expression statement
    // ========================================================

    generateExpression(node);
}

// ============================================================
// Public generate
// ============================================================

std::vector<IRInstruction> IRGenerator::generate(
    const std::vector<ASTNode*>& nodes
)
{
    instructions.clear();
    stringLabels.clear();
    stringDeclarations.clear();

    tempCounter = 0;
    labelCounter = 0;
    stringCounter = 0;

    for (ASTNode* node : nodes)
    {
        generate(node);
    }

    // String literals live in read-only storage and must be
    // emitted before code.
    if (!stringDeclarations.empty())
    {
        instructions.insert(
            instructions.begin(),
            stringDeclarations.begin(),
            stringDeclarations.end());
    }

    return instructions;
}

// ============================================================
// Compatibility function
// ============================================================

std::vector<IRInstruction> generateIR(
    const std::vector<ASTNode*>& program
)
{
    IRGenerator generator;

    return generator.generate(program);
}

// ============================================================
// Print IR
// ============================================================

void printIR(
    const std::vector<IRInstruction>& ir
)
{
    std::cout << "\n=== IR ===\n";

    for (const auto& inst : ir)
    {
        switch (inst.opcode)
        {
            // ------------------------------------------------
            // Assignment
            // ------------------------------------------------

            case IROpcode::ASSIGN:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1;
                break;

            // ------------------------------------------------
            // Arithmetic
            // ------------------------------------------------

            case IROpcode::ARRAY_DECL:
                std::cout
                    << "ARRAY_DECL "
                    << inst.result
                    << ", "
                    << inst.operand1;
                break;

            case IROpcode::GLOBAL_DECL:
                std::cout
                    << "GLOBAL_DECL "
                    << inst.result
                    << " : "
                    << inst.operand1
                    << ", size "
                    << inst.operand2;

                if (!inst.label.empty())
                    std::cout << ", init " << inst.label;

                break;

            case IROpcode::STRING_DECL:
                std::cout
                    << "STRING_DECL "
                    << inst.result
                    << ", size "
                    << inst.operand2;
                break;

            case IROpcode::ADDRESS:
                std::cout
                    << inst.result
                    << " = ADDRESS "
                    << inst.operand1
                    << ", "
                    << inst.operand2;
                break;

            case IROpcode::LOAD:
                std::cout
                    << inst.result
                    << " = LOAD "
                    << inst.operand1;
                break;

            case IROpcode::STORE:
                std::cout
                    << "STORE "
                    << inst.operand1
                    << ", "
                    << inst.operand2;
                break;

            case IROpcode::ADD:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " + "
                    << inst.operand2;
                break;

            case IROpcode::SUB:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " - "
                    << inst.operand2;
                break;

            case IROpcode::MUL:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " * "
                    << inst.operand2;
                break;

            case IROpcode::DIV:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " / "
                    << inst.operand2;
                break;

            case IROpcode::MOD:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " % "
                    << inst.operand2;
                break;

            // ------------------------------------------------
            // Bitwise
            // ------------------------------------------------

            case IROpcode::BIT_AND:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " & "
                    << inst.operand2;
                break;

            case IROpcode::BIT_OR:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " | "
                    << inst.operand2;
                break;

            case IROpcode::BIT_XOR:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " ^ "
                    << inst.operand2;
                break;

            case IROpcode::SHL:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " << "
                    << inst.operand2;
                break;

            case IROpcode::SHR:
                std::cout
                    << inst.result
                    << " = "
                    << inst.operand1
                    << " >> "
                    << inst.operand2;
                break;

            case IROpcode::NEG:
                std::cout
                    << inst.result
                    << " = -"
                    << inst.operand1;
                break;

            // ------------------------------------------------
            // Labels / jumps
            // ------------------------------------------------

            case IROpcode::LABEL:
                std::cout
                    << inst.label
                    << ":";
                break;

            case IROpcode::JUMP:
                std::cout
                    << "GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_FALSE:
                std::cout
                    << "IF_FALSE "
                    << inst.operand1
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_TRUE:
                std::cout
                    << "IF_TRUE "
                    << inst.operand1
                    << " GOTO "
                    << inst.label;
                break;

            // ------------------------------------------------
            // Direct conditional branches
            // ------------------------------------------------

            case IROpcode::JUMP_IF_EQ:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " == "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_NE:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " != "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_LT:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " < "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_LE:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " <= "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_GT:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " > "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            case IROpcode::JUMP_IF_GE:
                std::cout
                    << "IF "
                    << inst.operand1
                    << " >= "
                    << inst.operand2
                    << " GOTO "
                    << inst.label;
                break;

            // ------------------------------------------------
            // Functions
            // ------------------------------------------------

            case IROpcode::FUNCTION_BEGIN:
                std::cout
                    << "FUNCTION_BEGIN "
                    << inst.result
                    << " : "
                    << inst.operand1;
                break;

            case IROpcode::PARAM:
                std::cout
                    << "PARAM "
                    << inst.result
                    << " : "
                    << inst.operand1;
                break;

            case IROpcode::FUNCTION_END:
                std::cout
                    << "FUNCTION_END "
                    << inst.result;
                break;

            // ------------------------------------------------
            // Function calls
            // ------------------------------------------------

            case IROpcode::ARG:
                std::cout << "ARG " << inst.operand1;
                break;

            case IROpcode::CALL:
                std::cout
                    << inst.result
                    << " = CALL "
                    << inst.label
                    << ", "
                    << inst.operand1;
                break;

            // ------------------------------------------------
            // Return
            // ------------------------------------------------

            case IROpcode::RETURN:
                std::cout
                    << "RETURN "
                    << inst.operand1;
                break;

            case IROpcode::PHI:
                std::cout
                    << inst.result
                    << " = PHI "
                    << inst.operand1;
                if (!inst.operand2.empty())
                {
                    std::cout << ", " << inst.operand2;
                }
                break;

            // ------------------------------------------------
            // Unknown
            // ------------------------------------------------

            default:
                std::cout
                    << "<unknown IR instruction>";
                break;
        }

        std::cout << '\n';
    }
}