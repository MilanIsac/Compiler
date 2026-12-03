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
    bool usesPrint = false;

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

    bool isNumber(const std::string& value) const;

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
        const std::string& label
    );

    void emitCallArgument(
        std::ostream& out,
        const std::string& operand,
        int index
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

public:
    CodeGenerator();

    bool generate(
        const std::vector<IRInstruction>& instructions,
        const std::string& filename
    );
};

#endif