#ifndef IR_H
#define IR_H

#include "ast.h"

#include <string>
#include <unordered_map>
#include <vector>

enum class IROpcode {
    ASSIGN,

    // Arrays / memory
    ARRAY_DECL,
    ALLOC,

    // File-scope variable with static storage.
    GLOBAL_DECL,

    // Read-only string literal in .rodata.
    STRING_DECL,
    ADDRESS,
    PTR_ADDRESS,
    COPY_OBJECT,
    LOAD,
    STORE,

    ADD,
    SUB,
    MUL,
    DIV,
    MOD,

    BIT_AND,
    BIT_OR,
    BIT_XOR,
    SHL,
    SHR,
    NEG,

    CMP_EQ,
    CMP_NE,
    CMP_LT,
    CMP_LE,
    CMP_GT,
    CMP_GE,

    LABEL,
    JUMP,

    JUMP_IF_FALSE,
    JUMP_IF_TRUE,

    // Direct conditional branches
    JUMP_IF_EQ,
    JUMP_IF_NE,
    JUMP_IF_LT,
    JUMP_IF_LE,
    JUMP_IF_GT,
    JUMP_IF_GE,

    // Functions
    FUNCTION_BEGIN,
    PARAM,
    FUNCTION_END,
    
    ARG,
    CALL,
    CALL_INDIRECT,

    // Address of a function (used for function pointers)
    FUNC_ADDR,

    // Explicit type conversion
    CAST,

    RETURN,
    PHI,
};

struct IRInstruction {
    IROpcode opcode;

    std::string result;
    std::string operand1;
    std::string operand2;

    std::string label;

    // Optional value type metadata.  Used by code generation to
    // distinguish floating-point operations, arguments, returns and
    // memory accesses from their integer/pointer counterparts.
    std::string valueType;
};

// Generate IR from AST/program
std::vector<IRInstruction> generateIR(
    const std::vector<ASTNode*>& program
);

// Print IR
void printIR(
    const std::vector<IRInstruction>& ir
);

class IRGenerator {

private:
    int tempCounter;
    int labelCounter;

    std::vector<IRInstruction> instructions;
    std::vector<std::string> breakLabels;
    std::vector<std::string> continueLabels;
    std::string currentFuncName;

    // Return type of the function currently being generated.
    std::string currentReturnType;

    // String literal pool: raw bytes -> generated label.
    int stringCounter;
    std::unordered_map<std::string, std::string> stringLabels;
    std::vector<IRInstruction> stringDeclarations;

    std::string stringLabelFor(const std::string& value);

    // Insert an explicit conversion when a value of one numeric
    // type is used where another is required.
    std::string coerceValue(
        const std::string& value,
        const std::string& fromType,
        const std::string& toType
    );

    std::string newTemp();
    std::string newLabel();

    std::string generateExpression(ASTNode* node);

    // Compute the address of an lvalue (variable, array element,
    // struct member or dereferenced pointer).
    std::string generateLValueAddress(ASTNode* node);

    void generateArrayInitializer(
        ASTNode* node,
        const std::string& baseName,
        int elementSize
    );

    void generateStructInitializer(
        ASTNode* node,
        const std::string& baseName
    );

    void generateCondition(
        ASTNode* node,
        const std::string& trueLabel,
        const std::string& falseLabel
    );

    void generate(ASTNode* node);

public:
    IRGenerator();

    std::vector<IRInstruction> generate(
        const std::vector<ASTNode*>& nodes
    );
};

#endif