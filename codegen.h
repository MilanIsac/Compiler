#ifndef CODEGEN_H
#define CODEGEN_H

#include "ir.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <ostream>

class CodeGenerator {
private:
    // Stack slot for every variable / temporary.
    std::unordered_map<std::string, int> stackOffsets;

    // Base stack offset and element count for arrays.
    std::unordered_map<std::string, int> arrayOffsets;
    std::unordered_map<std::string, int> arraySizes;

    // Set of variables and temporaries that hold 64-bit pointers
    std::unordered_set<std::string> pointerVars;

    // Functions whose return type is a pointer.
    std::unordered_set<std::string> pointerReturnFunctions;

    // Declared parameter types for every defined function.
    std::unordered_map<std::string, std::vector<std::string>>
        functionParameterTypes;

    bool usesPrint = false;

    // File-scope (static storage) variables.
    std::unordered_set<std::string> globalNames;
    std::unordered_map<std::string, int> globalSizes;
    std::unordered_map<std::string, int> globalWidths;
    std::unordered_map<std::string, std::string> globalInitializers;

    // Read-only string literals.
    std::unordered_set<std::string> stringLabels;
    std::unordered_map<std::string, std::string> stringValues;

    bool isGlobalName(const std::string& name) const;
    bool isStringLabel(const std::string& name) const;

    // Internal assembler label for a C global.  Mangling avoids
    // clashes with assembler register names such as 'ch' or 'ax'.
    static std::string globalLabel(const std::string& name);

    void collectStringDeclarations(
        const std::vector<IRInstruction>& instructions
    );

    void emitStringData(std::ostream& out);

    void collectGlobalDeclarations(
        const std::vector<IRInstruction>& instructions
    );

    void emitGlobalData(std::ostream& out);

    void emitGlobalLoad(
        std::ostream& out,
        const std::string& name,
        const std::string& targetRegister
    );

    void emitGlobalStore(
        std::ostream& out,
        const std::string& name,
        const std::string& operand
    );

    // Current stack size in bytes.
    int stackSize;

    // Name of the function currently being generated.
    std::string currentFunction;

    // Exit label of the current function.
    std::string currentFunctionExit;

    // Whether we are currently inside a function.
    bool insideFunction;

    // Number of parameters encountered in the current function.
    int parameterIndex;
    int parameterFloatIndex;

    bool isNumber(const std::string& value) const;
    bool isFloatLiteral(const std::string& value) const;
    bool isFloatingType(const std::string& type) const;
    bool isDoubleType(const std::string& type) const;

    void emitFloatOperand(
        std::ostream& out,
        const std::string& operand,
        const std::string& type,
        const std::string& xmmRegister
    );

    void emitFloatStore(
        std::ostream& out,
        const std::string& name,
        const std::string& type,
        const std::string& xmmRegister
    );

    void emitFloatBinary(
        std::ostream& out,
        const IRInstruction& inst,
        const std::string& doubleOp,
        const std::string& floatOp
    );

    void collectOperands(
        const std::vector<IRInstruction>& instructions
    );

    int getOffset(const std::string& name);

    void emitOperand(
        std::ostream& out,
        const std::string& operand,
        const std::string& targetRegister
    );

    void emitArrayAddress(
        std::ostream& out,
        const std::string& arrayName,
        const std::string& byteOffset,
        const std::string& targetRegister
    );

    void storeAddress(
        std::ostream& out,
        const std::string& name,
        const std::string& sourceRegister
    );

    void emitLoad(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitStore(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitPointerAddress(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitObjectCopy(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitCast(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitFunctionAddress(
        std::ostream& out,
        const IRInstruction& inst
    );

    void emitComparisonJump(
        std::ostream& out,
        IROpcode opcode,
        const std::string& operand1,
        const std::string& operand2,
        const std::string& label,
        const std::string& type
    );

    void emitCallArgument(
        std::ostream& out,
        const std::string& operand,
        const std::string& type,
        int index,
        bool promoteToDouble = false,
        bool narrowToFloat = false
    );

    void resetFunctionState();

    int calculateStackSize() const;

    std::string makeSafeFunctionExitLabel(
        const std::string& functionName
    ) const;

    void emitFunctionPrologue(
        std::ostream& out,
        const std::string& functionName
    );

    void emitFunctionEpilogue(
        std::ostream& out
    );

    void emitParameterMove(
        std::ostream& out,
        const std::string& parameterName,
        int parameterIndex
    );

    void emitFloatParameterMove(
        std::ostream& out,
        const std::string& parameterName,
        int parameterIndex,
        const std::string& type
    );

public:
    CodeGenerator();

    bool generate(
        const std::vector<IRInstruction>& instructions,
        const std::string& filename
    );
};

#endif