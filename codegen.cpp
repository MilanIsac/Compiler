#include "codegen.h"

#include <fstream>
#include <iostream>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <cstdint>
#include <algorithm>

using namespace std;


// ============================================================
// Constructor
// ============================================================

CodeGenerator::CodeGenerator()
    : stackSize(0),
      currentFunction(""),
      currentFunctionExit(""),
      insideFunction(false),
      parameterIndex(0),
      parameterFloatIndex(0)
{
}


// ============================================================
// Check whether a string is an integer number
// ============================================================

bool CodeGenerator::isNumber(const string& value) const
{
    if (value.empty()) {
        return false;
    }

    size_t start = 0;

    if (value[0] == '-' || value[0] == '+') {
        if (value.size() == 1) {
            return false;
        }

        start = 1;
    }

    for (size_t i = start; i < value.size(); ++i) {
        if (!isdigit(static_cast<unsigned char>(value[i]))) {
            return false;
        }
    }

    return true;
}

// ============================================================
// Floating-point helpers
// ============================================================

bool CodeGenerator::isFloatLiteral(const string& value) const
{
    if (value.empty())
        return false;

    // Plain integer literals are converted by the integer paths.
    // Only a decimal point or an exponent makes a literal floating.
    if (value.find('.') == string::npos &&
        value.find('e') == string::npos &&
        value.find('E') == string::npos)
    {
        return false;
    }

    char* end = nullptr;
    std::strtod(value.c_str(), &end);

    return end != value.c_str() && *end == '\0';
}

bool CodeGenerator::isFloatingType(const string& type) const
{
    if (type.find('*') != string::npos)
        return false;

    return type.find("float") != string::npos ||
           type.find("double") != string::npos;
}

bool CodeGenerator::isDoubleType(const string& type) const
{
    return isFloatingType(type) &&
           type.find("double") != string::npos;
}

static uint64_t doubleBitPattern(double value)
{
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static uint32_t floatBitPattern(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Load a floating-point operand into an XMM register.  The IR
// guarantees that both operands of a floating operation have the
// same type, but integer literals are still accepted as a fallback
// and converted on the fly.
void CodeGenerator::emitFloatOperand(
    ostream& out,
    const string& operand,
    const string& type,
    const string& xmmRegister)
{
    bool isDouble = isDoubleType(type);
    const char* memorySize = isDouble ? "QWORD" : "DWORD";
    const char* moveSuffix = isDouble ? "sd" : "ss";

    if (operand.empty())
    {
        out << "    pxor " << xmmRegister << ", " << xmmRegister << "\n";
        return;
    }

    if (isNumber(operand))
    {
        out << "    mov eax, " << operand << "\n";
        out << "    cvtsi2" << moveSuffix << " " << xmmRegister << ", eax\n";
        return;
    }

    if (isFloatLiteral(operand))
    {
        try
        {
            double number = std::stod(operand);

            if (isDouble)
            {
                out << "    mov rax, "
                    << doubleBitPattern(number) << "\n";
                out << "    movq " << xmmRegister << ", rax\n";
            }
            else
            {
                out << "    mov eax, "
                    << floatBitPattern(static_cast<float>(number)) << "\n";
                out << "    movd " << xmmRegister << ", eax\n";
            }
        }
        catch (...)
        {
            out << "    pxor " << xmmRegister << ", " << xmmRegister << "\n";
        }

        return;
    }

    if (isGlobalName(operand))
    {
        out << "    mov" << moveSuffix << " " << xmmRegister
            << ", " << memorySize << " PTR [rip+"
            << globalLabel(operand) << "]\n";
        return;
    }

    int offset = getOffset(operand);
    out << "    mov" << moveSuffix << " " << xmmRegister
        << ", " << memorySize << " PTR [rbp" << offset << "]\n";
}

// Store the XMM register into a floating-point local/global.
void CodeGenerator::emitFloatStore(
    ostream& out,
    const string& name,
    const string& type,
    const string& xmmRegister)
{
    bool isDouble = isDoubleType(type);
    const char* memorySize = isDouble ? "QWORD" : "DWORD";
    const char* moveSuffix = isDouble ? "sd" : "ss";

    if (isGlobalName(name))
    {
        out << "    mov" << moveSuffix << " " << memorySize
            << " PTR [rip+" << globalLabel(name) << "], "
            << xmmRegister << "\n";
        return;
    }

    int offset = getOffset(name);
    out << "    mov" << moveSuffix << " " << memorySize
        << " PTR [rbp" << offset << "], "
        << xmmRegister << "\n";
}

void CodeGenerator::emitFloatBinary(
    ostream& out,
    const IRInstruction& inst,
    const string& doubleOp,
    const string& floatOp)
{
    bool isDouble = isDoubleType(inst.valueType);

    emitFloatOperand(out, inst.operand1, inst.valueType, "xmm0");
    emitFloatOperand(out, inst.operand2, inst.valueType, "xmm1");

    out << "    " << (isDouble ? doubleOp : floatOp)
        << " xmm0, xmm1\n";

    emitFloatStore(out, inst.result, inst.valueType, "xmm0");
}


// ============================================================
// File-scope variables
// ============================================================

bool CodeGenerator::isGlobalName(const string& name) const
{
    return globalNames.find(name) != globalNames.end();
}

string CodeGenerator::globalLabel(const string& name)
{
    return "__g_" + name;
}

void CodeGenerator::collectGlobalDeclarations(
    const vector<IRInstruction>& instructions)
{
    globalNames.clear();
    globalSizes.clear();
    globalWidths.clear();
    globalInitializers.clear();

    for (const auto& inst : instructions)
    {
        if (inst.opcode != IROpcode::GLOBAL_DECL)
            continue;

        int size = 0;

        try
        {
            size = std::stoi(inst.operand2);
        }
        catch (...)
        {
            size = 0;
        }

        const string& type = inst.operand1;

        int width = 4;

        if (type.find("(*)") != string::npos ||
            type.find('*') != string::npos)
        {
            width = 8;
        }
        else if (type.find("char") != string::npos)
        {
            width = 1;
        }
        else if (type.find("short") != string::npos)
        {
            width = 2;
        }
        else if (type.find("long") != string::npos ||
                 type == "double")
        {
            width = 8;
        }

        if (width > size && size > 0)
            width = size;

        if (size <= 0 && globalNames.count(inst.result))
        {
            // A later 'extern' declaration must not erase the
            // storage information from an earlier definition.
            continue;
        }

        globalNames.insert(inst.result);
        globalSizes[inst.result] = size;
        globalWidths[inst.result] = width;
        globalInitializers[inst.result] = inst.label;
    }
}

void CodeGenerator::emitGlobalData(ostream& out)
{
    if (globalNames.empty())
        return;

    out << ".data\n";

    for (const auto& inst : globalInitializers)
    {
        const string& name = inst.first;
        const string& initializer = inst.second;

        int size = globalSizes[name];
        int width = globalWidths[name];

        // External declarations have no storage.
        if (size <= 0)
        {
            out << ".set " << globalLabel(name)
                << ", \"" << name << "\"\n";
            continue;
        }

        if (width <= 0)
            width = 4;

        int align = width;

        if (align < 1) align = 1;
        if (align > 8) align = 8;

        out << ".globl " << globalLabel(name) << "\n";

        if (align > 1)
            out << ".align " << align << "\n";

        out << globalLabel(name) << ":\n";

        if (!initializer.empty())
        {
            vector<string> entries;
            string current;

            for (char c : initializer)
            {
                if (c == ',')
                {
                    entries.push_back(current);
                    current.clear();
                }
                else
                {
                    current.push_back(c);
                }
            }

            entries.push_back(current);

            int emittedBytes = 0;

            for (const string& entry : entries)
            {
                int offset = emittedBytes;
                int entryWidth = width;
                string value = entry;

                size_t first = entry.find(':');

                if (first != string::npos)
                {
                    size_t second = entry.find(':', first + 1);

                    if (second != string::npos)
                    {
                        try
                        {
                            offset = std::stoi(entry.substr(0, first));
                            entryWidth = std::stoi(
                                entry.substr(first + 1, second - first - 1));
                            value = entry.substr(second + 1);
                        }
                        catch (...)
                        {
                            offset = emittedBytes;
                            entryWidth = width;
                            value = entry;
                        }
                    }
                }

                if (entryWidth <= 0)
                    entryWidth = width;

                if (offset > emittedBytes)
                    out << "    .zero " << (offset - emittedBytes) << "\n";

                const char* directive =
                    entryWidth == 1 ? ".byte" :
                    entryWidth == 2 ? ".word" :
                    entryWidth == 8 ? ".quad" : ".long";

                out << "    " << directive << " " << value << "\n";

                emittedBytes = offset + entryWidth;
            }

            if (emittedBytes < size)
                out << "    .zero " << (size - emittedBytes) << "\n";
        }
        else
        {
            out << "    .zero " << size << "\n";
        }

        // Export the original C name as an alias of the mangled
        // assembler label.
        out << ".globl \"" << name << "\"\n";
        out << ".set \"" << name << "\", " << globalLabel(name) << "\n";
    }

    out << "\n";
}

bool CodeGenerator::isStringLabel(const string& name) const
{
    return stringLabels.find(name) != stringLabels.end();
}

void CodeGenerator::collectStringDeclarations(
    const vector<IRInstruction>& instructions)
{
    stringLabels.clear();
    stringValues.clear();

    for (const auto& inst : instructions)
    {
        if (inst.opcode != IROpcode::STRING_DECL)
            continue;

        stringLabels.insert(inst.result);
        stringValues[inst.result] = inst.operand1;
    }
}

void CodeGenerator::emitStringData(ostream& out)
{
    if (stringLabels.empty())
        return;

    out << ".section .rodata\n";

    for (const auto& entry : stringValues)
    {
        const string& label = entry.first;
        const string& value = entry.second;

        out << label << ":\n";

        // Emit bytes explicitly so embedded NULs, newlines and
        // other control characters survive.
        for (unsigned char c : value)
        {
            out << "    .byte " << static_cast<int>(c) << "\n";
        }

        // Trailing NUL terminator.
        out << "    .byte 0\n";
    }

    out << "\n";
}

void CodeGenerator::emitGlobalLoad(
    ostream& out,
    const string& name,
    const string& targetRegister)
{
    int width = 4;

    auto it = globalWidths.find(name);

    if (it != globalWidths.end())
        width = it->second;

    if (width == 8)
    {
        out << "    mov rax, QWORD PTR [rip+" << globalLabel(name) << "]\n";

        if (targetRegister != "rax")
        {
            out << "    mov " << targetRegister << ", eax\n";
        }
    }
    else if (width == 1)
    {
        out << "    movsx " << targetRegister
            << ", BYTE PTR [rip+" << globalLabel(name) << "]\n";
    }
    else if (width == 2)
    {
        out << "    movsx " << targetRegister
            << ", WORD PTR [rip+" << globalLabel(name) << "]\n";
    }
    else
    {
        out << "    mov " << targetRegister
            << ", DWORD PTR [rip+" << globalLabel(name) << "]\n";
    }
}

void CodeGenerator::emitGlobalStore(
    ostream& out,
    const string& name,
    const string& operand)
{
    int width = 4;

    auto it = globalWidths.find(name);

    if (it != globalWidths.end())
        width = it->second;

    if (width == 8)
    {
        if (operand.empty())
        {
            out << "    xor rax, rax\n";
        }
        else if (isNumber(operand))
        {
            out << "    mov rax, " << operand << "\n";
        }
        else if (isGlobalName(operand))
        {
            emitGlobalLoad(out, operand, "rax");
        }
        else
        {
            int offset = getOffset(operand);
            out << "    mov rax, QWORD PTR [rbp" << offset << "]\n";
        }

        out << "    mov QWORD PTR [rip+" << globalLabel(name) << "], rax\n";
        return;
    }

    emitOperand(out, operand, "eax");

    if (width == 1)
        out << "    mov BYTE PTR [rip+" << globalLabel(name) << "], al\n";
    else if (width == 2)
        out << "    mov WORD PTR [rip+" << globalLabel(name) << "], ax\n";
    else
        out << "    mov DWORD PTR [rip+" << globalLabel(name) << "], eax\n";
}

// ============================================================
// Reset state for a new function
// ============================================================

void CodeGenerator::resetFunctionState()
{
    stackOffsets.clear();
    arrayOffsets.clear();
    arraySizes.clear();
    pointerVars.clear();
    stackSize = 0;

    currentFunction.clear();
    currentFunctionExit.clear();

    parameterIndex = 0;
}


// ============================================================
// Calculate stack size
//
// Each variable/temp occupies 8 bytes.
//
// We align the final stack size to 16 bytes because the
// System V x86-64 ABI requires proper stack alignment.
// ============================================================

int CodeGenerator::calculateStackSize() const
{
    int bytes = 0;

    for (const auto& item : arraySizes)
    {
        bytes += item.second * 4;
    }

    bytes += static_cast<int>(stackOffsets.size()) * 8;

    if (bytes == 0)
        return 0;

    return (bytes + 15) & ~15;
}


// ============================================================
// Collect variables and temporaries used by one function
// ============================================================

void CodeGenerator::collectOperands(
    const vector<IRInstruction>& instructions
)
{
    stackOffsets.clear();
    arrayOffsets.clear();
    arraySizes.clear();

    // --------------------------------------------------------
    // First allocate array storage.
    //
    // Every int occupies 4 bytes.
    // --------------------------------------------------------
    int nextOffset = 0;

    for (const auto& inst : instructions)
    {
        if (inst.opcode == IROpcode::ARRAY_DECL ||
            inst.opcode == IROpcode::ALLOC)
        {
            int size = 0;

            try
            {
                size = std::stoi(
                    inst.opcode == IROpcode::ALLOC
                        ? inst.operand1
                        : inst.operand1);
            }
            catch (...)
            {
                size = 0;
            }

            if (size <= 0)
                continue;

            // ALLOC specifies a byte count; ARRAY_DECL specifies
            // a number of 4-byte elements.
            int units =
                inst.opcode == IROpcode::ALLOC
                    ? (size + 3) / 4
                    : size;

            int bytes = (units * 4 + 7) & ~7;
            nextOffset -= bytes;
            arrayOffsets[inst.result] = nextOffset;
            arraySizes[inst.result] = units;
        }
    }

    // --------------------------------------------------------
    // Allocate ordinary variables and temporaries.
    // --------------------------------------------------------
    auto isArrayName = [&](const string& name)
    {
        return arrayOffsets.find(name) != arrayOffsets.end();
    };

    auto addOperand = [&](const string& operand)
    {
        if (operand.empty() || isNumber(operand))
            return;

        // Globals live in static storage, not in the stack frame.
        if (isGlobalName(operand))
            return;

        // String labels are addresses, not stack slots.
        if (isStringLabel(operand))
            return;

        if (!operand.empty() &&
            (operand[0] == '.' ||
             operand.find("label") == 0))
            return;

        if (isArrayName(operand))
            return;

        if (stackOffsets.find(operand) == stackOffsets.end())
        {
            nextOffset -= 8;
            stackOffsets[operand] = nextOffset;
        }
    };

    for (const auto& inst : instructions)
    {
        switch (inst.opcode)
        {
            case IROpcode::ARRAY_DECL:
            case IROpcode::ALLOC:
            case IROpcode::GLOBAL_DECL:
            case IROpcode::STRING_DECL:
                break;

            case IROpcode::ADDRESS:
                // operand1 is an array name or variable name, operand2 is a byte offset.
                addOperand(inst.result);
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::PTR_ADDRESS:
                addOperand(inst.result);
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::COPY_OBJECT:
                addOperand(inst.result);
                addOperand(inst.operand1);
                break;

            case IROpcode::LOAD:
                addOperand(inst.result);
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::STORE:
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::FUNC_ADDR:
                addOperand(inst.result);
                break;

            case IROpcode::CAST:
                addOperand(inst.result);
                addOperand(inst.operand1);
                break;

            case IROpcode::ASSIGN:
                addOperand(inst.result);
                addOperand(inst.operand1);
                break;

            case IROpcode::ADD:
            case IROpcode::SUB:
            case IROpcode::MUL:
            case IROpcode::DIV:
            case IROpcode::MOD:
            case IROpcode::BIT_AND:
            case IROpcode::BIT_OR:
            case IROpcode::BIT_XOR:
            case IROpcode::SHL:
            case IROpcode::SHR:
            case IROpcode::CMP_EQ:
            case IROpcode::CMP_NE:
            case IROpcode::CMP_LT:
            case IROpcode::CMP_LE:
            case IROpcode::CMP_GT:
            case IROpcode::CMP_GE:
                addOperand(inst.result);
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::NEG:
                addOperand(inst.result);
                addOperand(inst.operand1);
                break;

            case IROpcode::JUMP_IF_FALSE:
            case IROpcode::JUMP_IF_TRUE:
                addOperand(inst.operand1);
                break;

            case IROpcode::JUMP_IF_EQ:
            case IROpcode::JUMP_IF_NE:
            case IROpcode::JUMP_IF_LT:
            case IROpcode::JUMP_IF_LE:
            case IROpcode::JUMP_IF_GT:
            case IROpcode::JUMP_IF_GE:
                addOperand(inst.operand1);
                addOperand(inst.operand2);
                break;

            case IROpcode::RETURN:
                addOperand(inst.operand1);
                break;

            case IROpcode::PARAM:
                addOperand(inst.result);
                break;

            case IROpcode::ARG:
                addOperand(inst.operand1);
                break;

            case IROpcode::CALL:
                addOperand(inst.result);
                break;

            case IROpcode::CALL_INDIRECT:
                addOperand(inst.result);
                addOperand(inst.operand2);
                break;

            case IROpcode::LABEL:
            case IROpcode::JUMP:
            case IROpcode::FUNCTION_BEGIN:
            case IROpcode::FUNCTION_END:
            case IROpcode::PHI:
                break;
        }
    }

    pointerVars.clear();
    bool ptrChanged = true;
    while (ptrChanged)
    {
        ptrChanged = false;
        for (const auto& inst : instructions)
        {
            if (inst.opcode == IROpcode::ADDRESS ||
                inst.opcode == IROpcode::PTR_ADDRESS ||
                inst.opcode == IROpcode::FUNC_ADDR ||
                inst.opcode == IROpcode::STRING_DECL)
            {
                if (pointerVars.insert(inst.result).second)
                    ptrChanged = true;
            }
            else if (inst.opcode == IROpcode::PARAM)
            {
                if (!inst.operand1.empty() && inst.operand1.find('*') != string::npos)
                {
                    if (pointerVars.insert(inst.result).second)
                        ptrChanged = true;
                }
            }
            else if (inst.opcode == IROpcode::LOAD)
            {
                if (inst.operand2 == "8" ||
                    pointerVars.count(inst.result))
                {
                    if (pointerVars.insert(inst.result).second)
                        ptrChanged = true;
                }
            }
            else if (inst.opcode == IROpcode::CAST)
            {
                if (inst.operand2.find('*') != string::npos)
                {
                    if (pointerVars.insert(inst.result).second)
                        ptrChanged = true;
                }
            }
            else if (inst.opcode == IROpcode::ASSIGN)
            {
                if (pointerVars.count(inst.operand1) ||
                    isStringLabel(inst.operand1))
                {
                    if (pointerVars.insert(inst.result).second)
                        ptrChanged = true;
                }
            }
            else if (inst.opcode == IROpcode::CALL)
            {
                if (pointerReturnFunctions.count(inst.label))
                {
                    if (pointerVars.insert(inst.result).second)
                        ptrChanged = true;
                }
            }
        }
    }

    stackSize = calculateStackSize();
}

// ============================================================
// Get stack offset
// ============================================================

int CodeGenerator::getOffset(const string& name)
{
    auto it = stackOffsets.find(name);

    if (it != stackOffsets.end()) {
        return it->second;
    }

    int arrayBytes = 0;
    for (const auto& item : arraySizes)
    {
        arrayBytes += item.second * 4;
    }
    arrayBytes = (arrayBytes + 7) & ~7;

    // Allocate a new slot if necessary.
    int offset = -arrayBytes - 8 -
        static_cast<int>(stackOffsets.size()) * 8;

    stackOffsets[name] = offset;

    stackSize = calculateStackSize();

    return offset;
}


// ============================================================
// Emit an operand into a register
// ============================================================

void CodeGenerator::emitOperand(
    ostream& out,
    const string& operand,
    const string& targetRegister
)
{
    if (operand.empty()) {
        out << "    xor " << targetRegister
            << ", " << targetRegister << "\n";

        return;
    }

    // Immediate integer.
    if (isNumber(operand))
    {
        out << "    mov "
            << targetRegister
            << ", "
            << operand
            << "\n";

        return;
    }

    // File-scope variable.
    if (isGlobalName(operand))
    {
        emitGlobalLoad(out, operand, targetRegister);
        return;
    }

    // String literal: its address is the value.
    if (isStringLabel(operand))
    {
        string reg64 = targetRegister;

        if (reg64 == "eax" || reg64 == "ax" || reg64 == "al")
            reg64 = "rax";
        else if (reg64 == "ecx" || reg64 == "cx" || reg64 == "cl")
            reg64 = "rcx";
        else if (reg64 == "edx" || reg64 == "dx" || reg64 == "dl")
            reg64 = "rdx";
        else if (reg64 == "esi" || reg64 == "si")
            reg64 = "rsi";
        else if (reg64 == "edi" || reg64 == "di")
            reg64 = "rdi";
        else if (reg64 == "r8d") reg64 = "r8";
        else if (reg64 == "r9d") reg64 = "r9";

        out << "    lea " << reg64 << ", [rip+" << operand << "]\n";
        return;
    }

    // Variable / temporary.
    int offset = getOffset(operand);

    out << "    mov "
        << targetRegister
        << ", DWORD PTR [rbp"
        << offset
        << "]\n";
}


// ============================================================
// Emit array/memory address
// ============================================================

void CodeGenerator::emitArrayAddress(
    ostream& out,
    const string& arrayName,
    const string& byteOffset,
    const string& targetRegister)
{
    if (isGlobalName(arrayName))
    {
        out << "    lea " << targetRegister
            << ", [rip+" << globalLabel(arrayName) << "]\n";

        if (!byteOffset.empty() && byteOffset != "0")
        {
            if (isNumber(byteOffset))
            {
                out << "    add " << targetRegister
                    << ", " << byteOffset << "\n";
            }
            else
            {
                int offset = getOffset(byteOffset);

                out << "    mov ecx, DWORD PTR [rbp"
                    << offset << "]\n";
                out << "    add " << targetRegister << ", rcx\n";
            }
        }

        return;
    }

    int baseOffset = 0;
    auto it = arrayOffsets.find(arrayName);

    if (it != arrayOffsets.end())
    {
        baseOffset = it->second;
    }
    else
    {
        baseOffset = getOffset(arrayName);
    }

    // Array or variable base.
    out << "    lea " << targetRegister
        << ", [rbp"
        << baseOffset
        << "]\n";

    if (!byteOffset.empty() && byteOffset != "0")
    {
        if (isNumber(byteOffset))
        {
            out << "    add " << targetRegister
                << ", " << byteOffset << "\n";
        }
        else
        {
            int offset = getOffset(byteOffset);

            out << "    mov ecx, DWORD PTR [rbp"
                << offset
                << "]\n";

            out << "    add "
                << targetRegister
                << ", rcx\n";
        }
    }
}

// ============================================================
// Store a 64-bit address in a normal stack slot
// ============================================================

void CodeGenerator::storeAddress(
    ostream& out,
    const string& name,
    const string& sourceRegister)
{
    if (isGlobalName(name))
    {
        out << "    mov QWORD PTR [rip+" << globalLabel(name) << "], "
            << sourceRegister << "\n";
        return;
    }

    int offset = getOffset(name);

    out << "    mov QWORD PTR [rbp"
        << offset
        << "], "
        << sourceRegister
        << "\n";
}

// ============================================================
// Emit LOAD (width-aware)
// ============================================================

void CodeGenerator::emitLoad(
    ostream& out,
    const IRInstruction& inst)
{
    if (isGlobalName(inst.operand1))
    {
        out << "    mov rax, QWORD PTR [rip+"
            << globalLabel(inst.operand1) << "]\n";
    }
    else
    {
        int addressOffset = getOffset(inst.operand1);

        out << "    mov rax, QWORD PTR [rbp"
            << addressOffset
            << "]\n";
    }

    int resultOffset = getOffset(inst.result);

    if (inst.operand2 == "8" || pointerVars.count(inst.result))
    {
        out << "    mov rax, QWORD PTR [rax]\n";
        out << "    mov QWORD PTR [rbp"
            << resultOffset
            << "], rax\n";
    }
    else if (inst.operand2 == "1")
    {
        out << "    movzx eax, BYTE PTR [rax]\n";
        out << "    mov DWORD PTR [rbp"
            << resultOffset
            << "], eax\n";
    }
    else if (inst.operand2 == "2")
    {
        out << "    movsx eax, WORD PTR [rax]\n";
        out << "    mov DWORD PTR [rbp"
            << resultOffset
            << "], eax\n";
    }
    else
    {
        out << "    mov eax, DWORD PTR [rax]\n";
        out << "    mov DWORD PTR [rbp"
            << resultOffset
            << "], eax\n";
    }
}

// ============================================================
// Emit STORE (width-aware)
// ============================================================

void CodeGenerator::emitStore(
    ostream& out,
    const IRInstruction& inst)
{
    if (isGlobalName(inst.operand1))
    {
        out << "    mov rax, QWORD PTR [rip+"
            << globalLabel(inst.operand1) << "]\n";
    }
    else
    {
        int addressOffset = getOffset(inst.operand1);

        out << "    mov rax, QWORD PTR [rbp"
            << addressOffset
            << "]\n";
    }

    // A floating-point literal stored directly into memory (array
    // or struct member) needs its IEEE-754 bit pattern.
    if (isFloatLiteral(inst.operand2) && !pointerVars.count(inst.operand2))
    {
        try
        {
            double number = std::stod(inst.operand2);

            if (inst.label == "8")
            {
                out << "    mov rcx, " << doubleBitPattern(number) << "\n";
                out << "    mov QWORD PTR [rax], rcx\n";
            }
            else if (inst.label == "1" || inst.label == "2")
            {
                emitOperand(
                    out,
                    std::to_string(static_cast<long long>(number)),
                    "ecx");
                out << "    mov "
                    << (inst.label == "1" ? "BYTE" : "WORD")
                    << " PTR [rax], "
                    << (inst.label == "1" ? "cl" : "cx")
                    << "\n";
            }
            else
            {
                out << "    mov ecx, "
                    << floatBitPattern(static_cast<float>(number))
                    << "\n";
                out << "    mov DWORD PTR [rax], ecx\n";
            }
        }
        catch (...)
        {
        }

        return;
    }

    if (inst.label == "8" || pointerVars.count(inst.operand2))
    {
        if (isNumber(inst.operand2))
        {
            out << "    mov rcx, " << inst.operand2 << "\n";
        }
        else if (isGlobalName(inst.operand2))
        {
            out << "    mov rcx, QWORD PTR [rip+"
                << globalLabel(inst.operand2) << "]\n";
        }
        else
        {
            int valOffset = getOffset(inst.operand2);
            out << "    mov rcx, QWORD PTR [rbp"
                << valOffset
                << "]\n";
        }

        out << "    mov QWORD PTR [rax], rcx\n";
    }
    else if (inst.label == "1")
    {
        emitOperand(out, inst.operand2, "ecx");
        out << "    mov BYTE PTR [rax], cl\n";
    }
    else if (inst.label == "2")
    {
        emitOperand(out, inst.operand2, "ecx");
        out << "    mov WORD PTR [rax], cx\n";
    }
    else
    {
        emitOperand(out, inst.operand2, "ecx");
        out << "    mov DWORD PTR [rax], ecx\n";
    }
}

// ============================================================
// Emit pointer + offset address computation
// ============================================================

void CodeGenerator::emitPointerAddress(
    ostream& out,
    const IRInstruction& inst)
{
    if (isNumber(inst.operand1))
    {
        out << "    mov rax, " << inst.operand1 << "\n";
    }
    else if (isGlobalName(inst.operand1))
    {
        emitGlobalLoad(out, inst.operand1, "rax");
    }
    else
    {
        int baseOffset = getOffset(inst.operand1);
        out << "    mov rax, QWORD PTR [rbp"
            << baseOffset
            << "]\n";
    }

    if (!inst.operand2.empty() && inst.operand2 != "0")
    {
        if (isNumber(inst.operand2))
        {
            out << "    add rax, " << inst.operand2 << "\n";
        }
        else if (isGlobalName(inst.operand2))
        {
            out << "    movsxd rcx, DWORD PTR [rip+"
                << globalLabel(inst.operand2) << "]\n";
            out << "    add rax, rcx\n";
        }
        else
        {
            int offset = getOffset(inst.operand2);
            out << "    movsx rcx, DWORD PTR [rbp"
                << offset
                << "]\n";
            out << "    add rax, rcx\n";
        }
    }

    storeAddress(out, inst.result, "rax");
}

// ============================================================
// Emit a struct / union object copy
// ============================================================

void CodeGenerator::emitObjectCopy(
    ostream& out,
    const IRInstruction& inst)
{
    int size = 0;

    try
    {
        size = std::stoi(inst.operand2);
    }
    catch (...)
    {
        size = 0;
    }

    if (size <= 0)
        return;

    // Dynamic copy: result and operand1 hold addresses.
    if (inst.label == "ptr")
    {
        int destinationOffset = getOffset(inst.result);
        int sourceOffset = getOffset(inst.operand1);

        out << "    mov rdi, QWORD PTR [rbp"
            << destinationOffset
            << "]\n";
        out << "    mov rsi, QWORD PTR [rbp"
            << sourceOffset
            << "]\n";
        out << "    mov rcx, " << size << "\n";
        out << "    rep movsb\n";
        return;
    }

    if (isGlobalName(inst.result))
        out << "    lea rdi, [rip+" << globalLabel(inst.result) << "]\n";
    else
    {
        int destinationOffset = 0;

        auto destination = arrayOffsets.find(inst.result);
        if (destination != arrayOffsets.end())
            destinationOffset = destination->second;
        else
            destinationOffset = getOffset(inst.result);

        out << "    lea rdi, [rbp" << destinationOffset << "]\n";
    }

    if (isGlobalName(inst.operand1))
        out << "    lea rsi, [rip+" << globalLabel(inst.operand1) << "]\n";
    else
    {
        int sourceOffset = 0;

        auto source = arrayOffsets.find(inst.operand1);
        if (source != arrayOffsets.end())
            sourceOffset = source->second;
        else
            sourceOffset = getOffset(inst.operand1);

        out << "    lea rsi, [rbp" << sourceOffset << "]\n";
    }
    out << "    mov rcx, " << size << "\n";
    out << "    rep movsb\n";
}

// ============================================================
// Emit a cast
// ============================================================

void CodeGenerator::emitCast(
    ostream& out,
    const IRInstruction& inst)
{
    // ========================================================
    // Floating-point conversions
    // ========================================================

    const string& targetType = inst.operand2;
    const string& sourceType = inst.valueType;

    bool targetFloating = isFloatingType(targetType);
    bool sourceFloating =
        !sourceType.empty() && isFloatingType(sourceType);

    if (targetFloating || sourceFloating)
    {
        int resultOffset = getOffset(inst.result);

        bool targetDouble = isDoubleType(targetType);

        // ------------------------------------------------
        // float <-> double
        // ------------------------------------------------
        if (targetFloating && sourceFloating)
        {
            bool sourceDouble = isDoubleType(sourceType);

            emitFloatOperand(out, inst.operand1, sourceType, "xmm0");

            if (targetDouble && !sourceDouble)
                out << "    cvtss2sd xmm0, xmm0\n";
            else if (!targetDouble && sourceDouble)
                out << "    cvtsd2ss xmm0, xmm0\n";

            emitFloatStore(out, inst.result, targetType, "xmm0");
            return;
        }

        // ------------------------------------------------
        // integer -> floating point
        // ------------------------------------------------
        if (targetFloating)
        {
            bool sourceWide =
                sourceType.find("long") != string::npos ||
                sourceType.find('*') != string::npos ||
                sourceType.find("(*)") != string::npos;

            if (isNumber(inst.operand1))
            {
                out << "    mov " << (sourceWide ? "rax" : "eax")
                    << ", " << inst.operand1 << "\n";
            }
            else if (isGlobalName(inst.operand1))
            {
                emitGlobalLoad(
                    out,
                    inst.operand1,
                    sourceWide ? "rax" : "eax");
            }
            else
            {
                int sourceOffset = getOffset(inst.operand1);
                out << "    mov " << (sourceWide ? "rax" : "eax")
                    << ", " << (sourceWide ? "QWORD" : "DWORD")
                    << " PTR [rbp" << sourceOffset << "]\n";
            }

            out << "    cvtsi2"
                << (targetDouble ? "sd" : "ss")
                << " xmm0, " << (sourceWide ? "rax" : "eax") << "\n";

            emitFloatStore(out, inst.result, targetType, "xmm0");
            return;
        }

        // ------------------------------------------------
        // floating point -> integer
        // ------------------------------------------------
        emitFloatOperand(out, inst.operand1, sourceType, "xmm0");

        bool targetWide =
            targetType.find("long") != string::npos ||
            targetType.find('*') != string::npos;

        out << "    cvtt"
            << (isDoubleType(sourceType) ? "sd" : "ss")
            << "2si " << (targetWide ? "rax" : "eax")
            << ", xmm0\n";

        if (targetWide)
            out << "    mov QWORD PTR [rbp"
                << resultOffset << "], rax\n";
        else
            out << "    mov DWORD PTR [rbp"
                << resultOffset << "], eax\n";

        return;
    }

    bool targetPointer =
        inst.operand2.find('*') != string::npos;

    // A pointer converted to a 64-bit integer (long / unsigned long)
    // must keep all 64 bits so that converting it back to a pointer
    // still yields the original address.
    bool targetWide =
        targetPointer ||
        inst.operand2.find("long") != string::npos ||
        inst.operand2.find("double") != string::npos;

    bool sourcePointer =
        pointerVars.count(inst.operand1);

    int resultOffset = getOffset(inst.result);

    if (targetPointer || sourcePointer)
    {
        if (isNumber(inst.operand1))
        {
            out << "    mov rax, " << inst.operand1 << "\n";
        }
        else
        {
            int sourceOffset = getOffset(inst.operand1);
            out << "    mov rax, QWORD PTR [rbp"
                << sourceOffset
                << "]\n";
        }

        if (targetWide)
        {
            out << "    mov QWORD PTR [rbp"
                << resultOffset
                << "], rax\n";
        }
        else
        {
            out << "    mov DWORD PTR [rbp"
                << resultOffset
                << "], eax\n";
        }
    }
    else
    {
        emitOperand(out, inst.operand1, "eax");
        out << "    mov DWORD PTR [rbp"
            << resultOffset
            << "], eax\n";
    }
}

// ============================================================
// Emit the address of a function
// ============================================================

void CodeGenerator::emitFunctionAddress(
    ostream& out,
    const IRInstruction& inst)
{
    // Functions are emitted with their C name (no global mangling).
    out << "    lea rax, [rip+" << inst.operand1 << "]\n";
    storeAddress(out, inst.result, "rax");
}

// ============================================================
// Emit comparison branch
// ============================================================

void CodeGenerator::emitComparisonJump(
    ostream& out,
    IROpcode opcode,
    const string& operand1,
    const string& operand2,
    const string& label,
    const string& type
)
{
    if (isFloatingType(type))
    {
        emitFloatOperand(out, operand1, type, "xmm0");
        emitFloatOperand(out, operand2, type, "xmm1");

        out << "    ucomis" << (isDoubleType(type) ? "d" : "s")
            << " xmm0, xmm1\n";

        switch (opcode)
        {
            case IROpcode::JUMP_IF_EQ:
                out << "    je " << label << "\n";
                break;

            case IROpcode::JUMP_IF_NE:
                out << "    jne " << label << "\n";
                break;

            case IROpcode::JUMP_IF_LT:
                out << "    jb " << label << "\n";
                break;

            case IROpcode::JUMP_IF_LE:
                out << "    jbe " << label << "\n";
                break;

            case IROpcode::JUMP_IF_GT:
                out << "    ja " << label << "\n";
                break;

            case IROpcode::JUMP_IF_GE:
                out << "    jae " << label << "\n";
                break;

            default:
                break;
        }

        return;
    }

    emitOperand(out, operand1, "eax");
    emitOperand(out, operand2, "ecx");

    out << "    cmp eax, ecx\n";

    switch (opcode)
    {
        case IROpcode::JUMP_IF_EQ:
            out << "    je " << label << "\n";
            break;

        case IROpcode::JUMP_IF_NE:
            out << "    jne " << label << "\n";
            break;

        case IROpcode::JUMP_IF_LT:
            out << "    jl " << label << "\n";
            break;

        case IROpcode::JUMP_IF_LE:
            out << "    jle " << label << "\n";
            break;

        case IROpcode::JUMP_IF_GT:
            out << "    jg " << label << "\n";
            break;

        case IROpcode::JUMP_IF_GE:
            out << "    jge " << label << "\n";
            break;

        default:
            break;
    }
}

void CodeGenerator::emitCallArgument(
    std::ostream& out,
    const std::string& operand,
    const std::string& type,
    int index,
    bool promoteToDouble,
    bool narrowToFloat
)
{
    if (isFloatingType(type))
    {
        static const char* floatRegisters[] =
        {
            "xmm0", "xmm1", "xmm2", "xmm3",
            "xmm4", "xmm5", "xmm6", "xmm7"
        };

        if (index >= 0 && index < 8)
        {
            emitFloatOperand(out, operand, type, floatRegisters[index]);

            // Convert the argument to the declared parameter type.
            if (narrowToFloat && isDoubleType(type))
            {
                out << "    cvtsd2ss "
                    << floatRegisters[index]
                    << ", "
                    << floatRegisters[index]
                    << "\n";
            }
            // Default argument promotion: a float passed to a
            // variadic (or double) parameter becomes a double.
            else if (promoteToDouble && !isDoubleType(type))
            {
                out << "    cvtss2sd "
                    << floatRegisters[index]
                    << ", "
                    << floatRegisters[index]
                    << "\n";
            }
        }
        else
        {
            std::cerr
                << "Code generation error: "
                << "more than 8 floating-point arguments are not "
                << "supported yet.\n";
        }

        return;
    }

    static const char* argumentRegisters32[] =
    {
        "edi",
        "esi",
        "edx",
        "ecx",
        "r8d",
        "r9d"
    };

    static const char* argumentRegisters64[] =
    {
        "rdi",
        "rsi",
        "rdx",
        "rcx",
        "r8",
        "r9"
    };

    if (index < 0 || index >= 6)
    {
        std::cerr
            << "Code generation error: "
            << "more than 6 integer function arguments are not supported yet.\n";

        return;
    }

    if (isStringLabel(operand))
    {
        out << "    lea " << argumentRegisters64[index]
            << ", [rip+" << operand << "]\n";
    }
    else if (isGlobalName(operand))
    {
        if (pointerVars.count(operand) ||
            globalWidths[operand] == 8)
        {
            emitGlobalLoad(out, operand, "rax");
            out << "    mov " << argumentRegisters64[index]
                << ", rax\n";
        }
        else
        {
            emitGlobalLoad(out, operand, "eax");
            out << "    mov " << argumentRegisters32[index]
                << ", eax\n";
        }
    }
    else if (pointerVars.count(operand))
    {
        const char* reg = argumentRegisters64[index];
        if (isNumber(operand))
        {
            out << "    mov " << reg << ", " << operand << "\n";
        }
        else
        {
            int offset = getOffset(operand);
            out << "    mov " << reg << ", QWORD PTR [rbp" << offset << "]\n";
        }
    }
    else
    {
        const char* reg = argumentRegisters32[index];
        if (isNumber(operand))
        {
            out << "    mov "
                << reg
                << ", "
                << operand
                << "\n";
        }
        else
        {
            int offset = getOffset(operand);
            out << "    mov "
                << reg
                << ", DWORD PTR [rbp"
                << offset
                << "]\n";
        }
    }
}

// ============================================================
// Create unique function exit label
// ============================================================

string CodeGenerator::makeSafeFunctionExitLabel(
    const string& functionName
) const
{
    string result = functionName;

    for (char& c : result)
    {
        if (!isalnum(static_cast<unsigned char>(c)) &&
            c != '_')
        {
            c = '_';
        }
    }

    return ".L_" + result + "_exit";
}


// ============================================================
// Emit function prologue
// ============================================================

void CodeGenerator::emitFunctionPrologue(
    ostream& out,
    const string& functionName
)
{
    out << ".globl " << functionName << "\n";
    out << functionName << ":\n";

    out << "    push rbp\n";
    out << "    mov rbp, rsp\n";

    if (stackSize > 0)
    {
        out << "    sub rsp, "
            << stackSize
            << "\n";
    }

    // Default return value = 0.
    out << "    xor eax, eax\n";

    out << "\n";
}


// ============================================================
// Emit function epilogue
// ============================================================

void CodeGenerator::emitFunctionEpilogue(
    ostream& out
)
{
    out << currentFunctionExit << ":\n";

    out << "    mov rsp, rbp\n";
    out << "    pop rbp\n";
    out << "    ret\n";

    out << "\n";
}


// ============================================================
// Move function parameters from ABI registers into stack slots
//
// System V AMD64 integer argument registers:
//
// arg1 -> edi
// arg2 -> esi
// arg3 -> edx
// arg4 -> ecx
// arg5 -> r8d
// arg6 -> r9d
//
// ============================================================

void CodeGenerator::emitParameterMove(
    ostream& out,
    const string& parameterName,
    int index
)
{
    static const vector<string> parameterRegisters32 =
    {
        "edi",
        "esi",
        "edx",
        "ecx",
        "r8d",
        "r9d"
    };

    static const vector<string> parameterRegisters64 =
    {
        "rdi",
        "rsi",
        "rdx",
        "rcx",
        "r8",
        "r9"
    };

    if (index < 0 ||
        index >= static_cast<int>(
            parameterRegisters32.size()))
    {
        cerr
            << "Error: more than 6 integer parameters "
            << "are currently unsupported.\n";

        return;
    }

    int offset = getOffset(parameterName);

    if (pointerVars.count(parameterName))
    {
        out << "    mov QWORD PTR [rbp"
            << offset
            << "], "
            << parameterRegisters64[index]
            << "\n";
    }
    else
    {
        out << "    mov DWORD PTR [rbp"
            << offset
            << "], "
            << parameterRegisters32[index]
            << "\n";
    }
}


// ============================================================
// Move a floating-point parameter from its ABI register into
// the function's stack slot.
//
// System V AMD64 vector argument registers:
//
// arg1 -> xmm0
// ...
// arg8 -> xmm7
// ============================================================

void CodeGenerator::emitFloatParameterMove(
    ostream& out,
    const string& parameterName,
    int index,
    const string& type
)
{
    static const char* floatRegisters[] =
    {
        "xmm0", "xmm1", "xmm2", "xmm3",
        "xmm4", "xmm5", "xmm6", "xmm7"
    };

    if (index < 0 || index >= 8)
    {
        cerr
            << "Error: more than 8 floating-point parameters "
            << "are currently unsupported.\n";

        return;
    }

    int offset = getOffset(parameterName);

    bool isDouble = isDoubleType(type);

    out << "    mov" << (isDouble ? "sd" : "ss")
        << " " << (isDouble ? "QWORD" : "DWORD")
        << " PTR [rbp" << offset << "], "
        << floatRegisters[index] << "\n";
}


// ============================================================
// Main code generation function
// ============================================================

bool CodeGenerator::generate(
    const vector<IRInstruction>& instructions,
    const string& filename
)
{
    ofstream out(filename);

    if (!out)
    {
        cerr
            << "Error: cannot open output file: "
            << filename
            << "\n";

        return false;
    }


    // ========================================================
    // File-scope storage
    // ========================================================

    collectGlobalDeclarations(instructions);
    collectStringDeclarations(instructions);

    pointerReturnFunctions.clear();
    functionParameterTypes.clear();

    std::string parameterFunction;

    for (const auto& inst : instructions)
    {
        if (inst.opcode == IROpcode::FUNCTION_BEGIN)
        {
            parameterFunction = inst.result;
            functionParameterTypes[parameterFunction];

            if (inst.operand1.find('*') != string::npos)
            {
                pointerReturnFunctions.insert(inst.result);
            }
        }
        else if (inst.opcode == IROpcode::PARAM)
        {
            if (!parameterFunction.empty())
            {
                functionParameterTypes[parameterFunction]
                    .push_back(inst.operand1);
            }
        }
        else if (inst.opcode == IROpcode::FUNCTION_END)
        {
            parameterFunction.clear();
        }
    }

    // ========================================================
    // Assembly header
    // ========================================================

    out << ".intel_syntax noprefix\n\n";

    emitStringData(out);
    emitGlobalData(out);

    out << ".text\n\n";


    // ========================================================
    // First pass:
    //
    // Split IR into top-level instructions and functions.
    //
    // This lets us calculate stack slots separately for every
    // function.
    // ========================================================

    vector<vector<IRInstruction>> functions;

    vector<IRInstruction> currentFunctionIR;

    bool collectingFunction = false;

    string functionName;


    // We keep top-level instructions here.
    vector<IRInstruction> mainIR;


    for (const auto& inst : instructions)
    {
        if (inst.opcode == IROpcode::FUNCTION_BEGIN)
        {
            // Start a new function.
            collectingFunction = true;

            currentFunctionIR.clear();

            functionName = inst.result;

            // Keep FUNCTION_BEGIN in the vector.
            currentFunctionIR.push_back(inst);

            continue;
        }


        if (inst.opcode == IROpcode::FUNCTION_END)
        {
            if (collectingFunction)
            {
                currentFunctionIR.push_back(inst);

                functions.push_back(
                    currentFunctionIR
                );

                currentFunctionIR.clear();

                collectingFunction = false;
                functionName.clear();
            }

            continue;
        }


        if (collectingFunction)
        {
            currentFunctionIR.push_back(inst);
        }
        else
        {
            mainIR.push_back(inst);
        }
    }


    // ========================================================
    // Generate top-level code as main.
    //
    // File-scope declarations alone should not synthesize a main
    // when the program already defines one.
    // ========================================================

    bool hasMainDefinition = false;

    for (const auto& functionIR : functions)
    {
        for (const auto& inst : functionIR)
        {
            if (inst.opcode == IROpcode::FUNCTION_BEGIN &&
                inst.result == "main")
            {
                hasMainDefinition = true;
                break;
            }
        }

        if (hasMainDefinition)
            break;
    }

    bool mainHasStatements = false;

    for (const auto& inst : mainIR)
    {
        if (inst.opcode != IROpcode::GLOBAL_DECL &&
            inst.opcode != IROpcode::STRING_DECL)
        {
            mainHasStatements = true;
            break;
        }
    }

    if (mainHasStatements && !hasMainDefinition)
    {
        resetFunctionState();

        currentFunction = "main";
        currentFunctionExit = ".L_main_exit";
        insideFunction = true;

        collectOperands(mainIR);

        out << ".globl main\n";
        out << "main:\n";

        out << "    push rbp\n";
        out << "    mov rbp, rsp\n";

        if (stackSize > 0)
        {
            out << "    sub rsp, "
                << stackSize
                << "\n";
        }

        // Default return value.
        out << "    xor eax, eax\n";

        out << "\n";


        // ====================================================
        // Generate instructions inside main
        // ====================================================

        int argumentIndex = 0;
        std::vector<std::string> pendingArguments;
        std::vector<std::string> pendingArgumentTypes;

        for (const auto& inst : mainIR)
        {
            switch (inst.opcode)
            {
                // ------------------------------------------------
                // Assignment
                // ------------------------------------------------

                case IROpcode::ASSIGN:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");

                        break;
                    }

                    if (isGlobalName(inst.result))
                    {
                        emitGlobalStore(out, inst.result, inst.operand1);
                        break;
                    }

                    int offset = getOffset(inst.result);
                    if (pointerVars.count(inst.result) || pointerVars.count(inst.operand1))
                    {
                        if (inst.operand1.empty())
                        {
                            out << "    xor rax, rax\n";
                        }
                        else if (isNumber(inst.operand1))
                        {
                            out << "    mov rax, " << inst.operand1 << "\n";
                        }
                        else if (isStringLabel(inst.operand1))
                        {
                            out << "    lea rax, [rip+" << inst.operand1 << "]\n";
                        }
                        else
                        {
                            int srcOffset = getOffset(inst.operand1);
                            out << "    mov rax, QWORD PTR [rbp" << srcOffset << "]\n";
                        }
                        out << "    mov QWORD PTR [rbp" << offset << "], rax\n";
                    }
                    else
                    {
                        emitOperand(
                            out,
                            inst.operand1,
                            "eax"
                        );

                        out
                            << "    mov DWORD PTR [rbp"
                            << offset
                            << "], eax\n";
                    }

                    break;
                }


                // ------------------------------------------------
                // ADD
                // ------------------------------------------------

                case IROpcode::ADD:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "addsd", "addss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    add eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // SUB
                // ------------------------------------------------

                case IROpcode::SUB:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "subsd", "subss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    sub eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // MUL
                // ------------------------------------------------

                case IROpcode::MUL:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "mulsd", "mulss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    imul eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // DIV
                // ------------------------------------------------

                case IROpcode::DIV:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "divsd", "divss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cdq\n";
                    out << "    idiv ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // MOD
                // ------------------------------------------------

                case IROpcode::MOD:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cdq\n";
                    out << "    idiv ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], edx\n";

                    break;
                }


                // ------------------------------------------------
                // BIT AND
                // ------------------------------------------------

                case IROpcode::BIT_AND:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    and eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // BIT OR
                // ------------------------------------------------

                case IROpcode::BIT_OR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    or eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // BIT XOR
                // ------------------------------------------------

                case IROpcode::BIT_XOR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    xor eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // SHIFT LEFT
                // ------------------------------------------------

                case IROpcode::SHL:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    mov ecx, ecx\n";
                    out << "    shl eax, cl\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // SHIFT RIGHT
                // ------------------------------------------------

                case IROpcode::SHR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    sar eax, cl\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // NEG
                // ------------------------------------------------

                case IROpcode::NEG:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm1");

                        out << "    pxor xmm0, xmm0\n";
                        out << "    subs"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";

                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    neg eax\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // Comparison producing a value
                // ------------------------------------------------

                case IROpcode::CMP_EQ:
                case IROpcode::CMP_NE:
                case IROpcode::CMP_LT:
                case IROpcode::CMP_LE:
                case IROpcode::CMP_GT:
                case IROpcode::CMP_GE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        emitFloatOperand(
                            out,
                            inst.operand2,
                            inst.valueType,
                            "xmm1");

                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";

                        const char* condition = "e";

                        switch (inst.opcode)
                        {
                            case IROpcode::CMP_EQ: condition = "e"; break;
                            case IROpcode::CMP_NE: condition = "ne"; break;
                            case IROpcode::CMP_LT: condition = "b"; break;
                            case IROpcode::CMP_LE: condition = "be"; break;
                            case IROpcode::CMP_GT: condition = "a"; break;
                            case IROpcode::CMP_GE: condition = "ae"; break;
                            default: break;
                        }

                        out << "    set" << condition << " al\n";
                        out << "    movzx eax, al\n";

                        int offset = getOffset(inst.result);

                        out << "    mov DWORD PTR [rbp"
                            << offset
                            << "], eax\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cmp eax, ecx\n";

                    string trueLabel =
                        ".L_cmp_true";

                    string falseLabel =
                        ".L_cmp_false";

                    string endLabel =
                        ".L_cmp_end";

                    // Use unique-ish labels based on result.
                    trueLabel += "_" + inst.result;
                    falseLabel += "_" + inst.result;
                    endLabel += "_" + inst.result;

                    for (char& c : trueLabel)
                    {
                        if (!isalnum(
                                static_cast<unsigned char>(c)) &&
                            c != '_')
                        {
                            c = '_';
                        }
                    }

                    for (char& c : falseLabel)
                    {
                        if (!isalnum(
                                static_cast<unsigned char>(c)) &&
                            c != '_')
                        {
                            c = '_';
                        }
                    }

                    for (char& c : endLabel)
                    {
                        if (!isalnum(
                                static_cast<unsigned char>(c)) &&
                            c != '_')
                        {
                            c = '_';
                        }
                    }

                    switch (inst.opcode)
                    {
                        case IROpcode::CMP_EQ:
                            out << "    je "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_NE:
                            out << "    jne "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_LT:
                            out << "    jl "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_LE:
                            out << "    jle "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_GT:
                            out << "    jg "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_GE:
                            out << "    jge "
                                << trueLabel
                                << "\n";
                            break;

                        default:
                            break;
                    }

                    out << "    mov eax, 0\n";
                    out << "    jmp "
                        << endLabel
                        << "\n";

                    out << trueLabel << ":\n";
                    out << "    mov eax, 1\n";

                    out << endLabel << ":\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // ------------------------------------------------
                // LABEL
                // ------------------------------------------------

                
                case IROpcode::ARRAY_DECL:
                case IROpcode::ALLOC:
                case IROpcode::GLOBAL_DECL:
                case IROpcode::STRING_DECL:
                {
                    // Storage is reserved in the function prologue
                    // or emitted in the data section.
                    break;
                }

                case IROpcode::ADDRESS:
                {
                    emitArrayAddress(
                        out,
                        inst.operand1,
                        inst.operand2,
                        "rax");

                    storeAddress(
                        out,
                        inst.result,
                        "rax");

                    break;
                }

                case IROpcode::PTR_ADDRESS:
                {
                    emitPointerAddress(out, inst);
                    break;
                }

                case IROpcode::COPY_OBJECT:
                {
                    emitObjectCopy(out, inst);
                    break;
                }

                case IROpcode::FUNC_ADDR:
                {
                    emitFunctionAddress(out, inst);
                    break;
                }

                case IROpcode::CAST:
                {
                    emitCast(out, inst);
                    break;
                }

                case IROpcode::LOAD:
                {
                    emitLoad(out, inst);
                    break;
                }

                case IROpcode::STORE:
                {
                    emitStore(out, inst);
                    break;
                }

case IROpcode::LABEL:
                {
                    out << inst.label << ":\n";
                    break;
                }


                // ------------------------------------------------
                // JUMP
                // ------------------------------------------------

                case IROpcode::JUMP:
                {
                    out
                        << "    jmp "
                        << inst.label
                        << "\n";

                    break;
                }


                // ------------------------------------------------
                // JUMP_IF_FALSE
                // ------------------------------------------------

                case IROpcode::JUMP_IF_FALSE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out << "    pxor xmm1, xmm1\n";
                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";
                        out << "    je " << inst.label << "\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    cmp eax, 0\n";

                    out
                        << "    je "
                        << inst.label
                        << "\n";

                    break;
                }


                // ------------------------------------------------
                // JUMP_IF_TRUE
                // ------------------------------------------------

                case IROpcode::JUMP_IF_TRUE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out << "    pxor xmm1, xmm1\n";
                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";
                        out << "    jne " << inst.label << "\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    cmp eax, 0\n";

                    out
                        << "    jne "
                        << inst.label
                        << "\n";

                    break;
                }


                // ------------------------------------------------
                // Direct conditional branches
                // ------------------------------------------------

                case IROpcode::JUMP_IF_EQ:
                case IROpcode::JUMP_IF_NE:
                case IROpcode::JUMP_IF_LT:
                case IROpcode::JUMP_IF_LE:
                case IROpcode::JUMP_IF_GT:
                case IROpcode::JUMP_IF_GE:
                {
                    emitComparisonJump(
                        out,
                        inst.opcode,
                        inst.operand1,
                        inst.operand2,
                        inst.label,
                        inst.valueType
                    );

                    break;
                }


                // ------------------------------------------------
                // RETURN
                // ------------------------------------------------

                case IROpcode::RETURN:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out
                            << "    jmp "
                            << currentFunctionExit
                            << "\n";

                        break;
                    }

                    if (!inst.operand1.empty())
                    {
                        if (pointerVars.count(inst.operand1))
                        {
                            if (isNumber(inst.operand1))
                            {
                                out << "    mov rax, " << inst.operand1 << "\n";
                            }
                            else
                            {
                                int offset = getOffset(inst.operand1);
                                out << "    mov rax, QWORD PTR [rbp" << offset << "]\n";
                            }
                        }
                        else
                        {
                            emitOperand(
                                out,
                                inst.operand1,
                                "eax"
                            );
                        }
                    }
                    else
                    {
                        out << "    xor eax, eax\n";
                    }

                    out
                        << "    jmp "
                        << currentFunctionExit
                        << "\n";

                    break;
                }


                // ------------------------------------------------
                // Function opcodes should not appear in main.
                // ------------------------------------------------

                case IROpcode::FUNCTION_BEGIN:
                case IROpcode::PARAM:
                case IROpcode::FUNCTION_END:
                case IROpcode::PHI:
                    break;

                // ====================================================
                // FUNCTION ARGUMENT
                // ====================================================

                case IROpcode::ARG:
                {
                    // Defer loading the argument register until the
                    // CALL instruction.  Evaluating another call in a
                    // later argument would otherwise clobber registers
                    // that were already set up.
                    pendingArguments.push_back(inst.operand1);
                    pendingArgumentTypes.push_back(
                        inst.valueType.empty() ? "int" : inst.valueType);

                    ++argumentIndex;
                    break;
                }

                // ====================================================
                // FUNCTION CALL
                // ====================================================

                case IROpcode::CALL:
                {
                    int argCount = 0;

                    try
                    {
                        argCount = std::stoi(inst.operand1);
                    }
                    catch (...)
                    {
                        argCount = 0;
                    }

                    if (argCount < 0)
                        argCount = 0;

                    if (static_cast<size_t>(argCount) > pendingArguments.size())
                        argCount = static_cast<int>(pendingArguments.size());

                    if (argCount > 6)
                    {
                        cerr
                            << "Code generation error: "
                            << "function calls with more than 6 arguments "
                            << "are not supported yet.\n";

                        out.close();
                        return false;
                    }

                    // Load the deferred argument registers now that
                    // all argument expressions have been evaluated.
                    // Only the last argCount entries belong to this
                    // call, which keeps nested calls correct.
                    size_t argStart =
                        pendingArguments.size() - static_cast<size_t>(argCount);

                    int intArgIndex = 0;
                    int floatArgIndex = 0;

                    std::vector<std::string> declaredParameters;

                    auto parameterIt =
                        functionParameterTypes.find(inst.label);

                    if (parameterIt != functionParameterTypes.end())
                    {
                        declaredParameters = parameterIt->second;
                    }

                    for (size_t i = argStart; i < pendingArguments.size(); ++i)
                    {
                        std::string argumentType =
                            i < pendingArgumentTypes.size()
                                ? pendingArgumentTypes[i]
                                : std::string("int");

                        size_t position = i - argStart;

                        std::string declaredType =
                            position < declaredParameters.size()
                                ? declaredParameters[position]
                                : std::string();

                        if (isFloatingType(argumentType))
                        {
                            bool promoteToDouble =
                                !isDoubleType(argumentType) &&
                                (declaredType.empty() ||
                                 isDoubleType(declaredType));

                            bool narrowToFloat =
                                isDoubleType(argumentType) &&
                                isFloatingType(declaredType) &&
                                !isDoubleType(declaredType);

                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                floatArgIndex++,
                                promoteToDouble,
                                narrowToFloat);
                        }
                        else
                        {
                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                intArgIndex++);
                        }
                    }

                    pendingArguments.resize(argStart);
                    pendingArgumentTypes.resize(argStart);

                    // System V ABI: AL holds the number of vector
                    // registers used for variadic calls.
                    out << "    mov eax, " << floatArgIndex << "\n";

                    out << "    call "
                        << inst.label
                        << "\n";

                    // Return value is in XMM0 or RAX/EAX.
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");
                    }
                    else
                    {
                        int offset = getOffset(inst.result);
                        if (pointerVars.count(inst.result))
                        {
                            out << "    mov QWORD PTR [rbp"
                                << offset
                                << "], rax\n";
                        }
                        else
                        {
                            out << "    mov DWORD PTR [rbp"
                                << offset
                                << "], eax\n";
                        }
                    }

                    // Ready for the next call.
                    argumentIndex = 0;

                    break;
                }

                case IROpcode::CALL_INDIRECT:
                {
                    int argCount = 0;

                    try
                    {
                        argCount = std::stoi(inst.operand1);
                    }
                    catch (...)
                    {
                        argCount = 0;
                    }

                    if (argCount < 0)
                        argCount = 0;

                    if (static_cast<size_t>(argCount) > pendingArguments.size())
                        argCount = static_cast<int>(pendingArguments.size());

                    if (argCount > 6)
                    {
                        cerr
                            << "Code generation error: "
                            << "function calls with more than 6 arguments "
                            << "are not supported yet.\n";

                        out.close();
                        return false;
                    }

                    size_t argStart =
                        pendingArguments.size() - static_cast<size_t>(argCount);

                    int intArgIndex = 0;
                    int floatArgIndex = 0;

                    std::vector<std::string> declaredParameters;

                    auto parameterIt =
                        functionParameterTypes.find(inst.label);

                    if (parameterIt != functionParameterTypes.end())
                    {
                        declaredParameters = parameterIt->second;
                    }

                    for (size_t i = argStart; i < pendingArguments.size(); ++i)
                    {
                        std::string argumentType =
                            i < pendingArgumentTypes.size()
                                ? pendingArgumentTypes[i]
                                : std::string("int");

                        size_t position = i - argStart;

                        std::string declaredType =
                            position < declaredParameters.size()
                                ? declaredParameters[position]
                                : std::string();

                        if (isFloatingType(argumentType))
                        {
                            bool promoteToDouble =
                                !isDoubleType(argumentType) &&
                                (declaredType.empty() ||
                                 isDoubleType(declaredType));

                            bool narrowToFloat =
                                isDoubleType(argumentType) &&
                                isFloatingType(declaredType) &&
                                !isDoubleType(declaredType);

                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                floatArgIndex++,
                                promoteToDouble,
                                narrowToFloat);
                        }
                        else
                        {
                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                intArgIndex++);
                        }
                    }

                    pendingArguments.resize(argStart);
                    pendingArgumentTypes.resize(argStart);

                    out << "    mov eax, " << floatArgIndex << "\n";

                    if (isNumber(inst.operand2))
                    {
                        out << "    mov rax, " << inst.operand2 << "\n";
                    }
                    else if (isGlobalName(inst.operand2))
                    {
                        emitGlobalLoad(out, inst.operand2, "rax");
                    }
                    else
                    {
                        int calleeOffset = getOffset(inst.operand2);
                        out << "    mov rax, QWORD PTR [rbp"
                            << calleeOffset
                            << "]\n";
                    }

                    out << "    call rax\n";

                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");
                    }
                    else
                    {
                        int offset = getOffset(inst.result);
                        if (pointerVars.count(inst.result))
                        {
                            out << "    mov QWORD PTR [rbp"
                                << offset
                                << "], rax\n";
                        }
                        else
                        {
                            out << "    mov DWORD PTR [rbp"
                                << offset
                                << "], eax\n";
                        }
                    }

                    argumentIndex = 0;

                    break;
                }
            }
        }


        // ========================================================
        // main epilogue
        // ========================================================

        out << "\n";
        out << currentFunctionExit << ":\n";

        out << "    mov rsp, rbp\n";
        out << "    pop rbp\n";
        out << "    ret\n";

        out << "\n";

        insideFunction = false;
    }


    // ========================================================
    // Generate user-defined functions
    // ========================================================

    for (const auto& functionIR : functions)
    {
        resetFunctionState();

        if (functionIR.empty()) {
            continue;
        }


        // --------------------------------------------------------
        // Find FUNCTION_BEGIN
        // --------------------------------------------------------

        string name;
        string returnType;

        for (const auto& inst : functionIR)
        {
            if (inst.opcode ==
                IROpcode::FUNCTION_BEGIN)
            {
                name = inst.result;
                returnType = inst.operand1;
                break;
            }
        }

        if (name.empty())
        {
            continue;
        }


        currentFunction = name;
        currentFunctionExit =
            makeSafeFunctionExitLabel(name);

        insideFunction = true;


        // --------------------------------------------------------
        // Collect all variables/temporaries.
        // --------------------------------------------------------

        collectOperands(functionIR);


        // --------------------------------------------------------
        // Function header
        // --------------------------------------------------------

        out << ".globl "
            << name
            << "\n";

        out << name
            << ":\n";

        out << "    push rbp\n";
        out << "    mov rbp, rsp\n";

        if (stackSize > 0)
        {
            out << "    sub rsp, "
                << stackSize
                << "\n";
        }

        // Default return value.
        out << "    xor eax, eax\n";

        out << "\n";


        // --------------------------------------------------------
        // Function body
        // --------------------------------------------------------

        parameterIndex = 0;
        parameterFloatIndex = 0;
        int argumentIndex = 0;
        std::vector<std::string> pendingArguments;
        std::vector<std::string> pendingArgumentTypes;

        for (const auto& inst : functionIR)
        {
            switch (inst.opcode)
            {
                // =================================================
                // FUNCTION_BEGIN
                // =================================================

                case IROpcode::FUNCTION_BEGIN:
                {
                    break;
                }


                // =================================================
                // PARAM
                //
                // Move ABI argument register into the function's
                // local stack slot.
                // =================================================

                case IROpcode::PARAM:
                {
                    if (isFloatingType(inst.operand1))
                    {
                        emitFloatParameterMove(
                            out,
                            inst.result,
                            parameterFloatIndex,
                            inst.operand1);

                        parameterFloatIndex++;
                    }
                    else
                    {
                        emitParameterMove(
                            out,
                            inst.result,
                            parameterIndex);

                        parameterIndex++;
                    }

                    break;
                }


                // =================================================
                // ASSIGN
                // =================================================

                case IROpcode::ASSIGN:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");

                        break;
                    }

                    if (isGlobalName(inst.result))
                    {
                        emitGlobalStore(out, inst.result, inst.operand1);
                        break;
                    }

                    int offset = getOffset(inst.result);
                    if (pointerVars.count(inst.result) || pointerVars.count(inst.operand1))
                    {
                        if (inst.operand1.empty())
                        {
                            out << "    xor rax, rax\n";
                        }
                        else if (isNumber(inst.operand1))
                        {
                            out << "    mov rax, " << inst.operand1 << "\n";
                        }
                        else if (isStringLabel(inst.operand1))
                        {
                            out << "    lea rax, [rip+" << inst.operand1 << "]\n";
                        }
                        else
                        {
                            int srcOffset = getOffset(inst.operand1);
                            out << "    mov rax, QWORD PTR [rbp" << srcOffset << "]\n";
                        }
                        out << "    mov QWORD PTR [rbp" << offset << "], rax\n";
                    }
                    else
                    {
                        emitOperand(
                            out,
                            inst.operand1,
                            "eax"
                        );

                        out
                            << "    mov DWORD PTR [rbp"
                            << offset
                            << "], eax\n";
                    }

                    break;
                }


                // =================================================
                // ADD
                // =================================================

                case IROpcode::ADD:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "addsd", "addss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    add eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // SUB
                // =================================================

                case IROpcode::SUB:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "subsd", "subss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    sub eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // MUL
                // =================================================

                case IROpcode::MUL:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "mulsd", "mulss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    imul eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // DIV
                // =================================================

                case IROpcode::DIV:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatBinary(out, inst, "divsd", "divss");
                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cdq\n";
                    out << "    idiv ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // MOD
                // =================================================

                case IROpcode::MOD:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cdq\n";
                    out << "    idiv ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], edx\n";

                    break;
                }


                // =================================================
                // BIT AND
                // =================================================

                case IROpcode::BIT_AND:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    and eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // BIT OR
                // =================================================

                case IROpcode::BIT_OR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    or eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // BIT XOR
                // =================================================

                case IROpcode::BIT_XOR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    xor eax, ecx\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // SHL
                // =================================================

                case IROpcode::SHL:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    shl eax, cl\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // SHR
                // =================================================

                case IROpcode::SHR:
                {
                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    sar eax, cl\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // NEG
                // =================================================

                case IROpcode::NEG:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm1");

                        out << "    pxor xmm0, xmm0\n";
                        out << "    subs"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";

                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    neg eax\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // Comparisons
                // =================================================

                case IROpcode::CMP_EQ:
                case IROpcode::CMP_NE:
                case IROpcode::CMP_LT:
                case IROpcode::CMP_LE:
                case IROpcode::CMP_GT:
                case IROpcode::CMP_GE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        emitFloatOperand(
                            out,
                            inst.operand2,
                            inst.valueType,
                            "xmm1");

                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";

                        const char* condition = "e";

                        switch (inst.opcode)
                        {
                            case IROpcode::CMP_EQ: condition = "e"; break;
                            case IROpcode::CMP_NE: condition = "ne"; break;
                            case IROpcode::CMP_LT: condition = "b"; break;
                            case IROpcode::CMP_LE: condition = "be"; break;
                            case IROpcode::CMP_GT: condition = "a"; break;
                            case IROpcode::CMP_GE: condition = "ae"; break;
                            default: break;
                        }

                        out << "    set" << condition << " al\n";
                        out << "    movzx eax, al\n";

                        int offset = getOffset(inst.result);

                        out << "    mov DWORD PTR [rbp"
                            << offset
                            << "], eax\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    emitOperand(
                        out,
                        inst.operand2,
                        "ecx"
                    );

                    out << "    cmp eax, ecx\n";

                    string base =
                        ".L_cmp_" + name +
                        "_" + inst.result;

                    for (char& c : base)
                    {
                        if (!isalnum(
                                static_cast<unsigned char>(c)) &&
                            c != '_')
                        {
                            c = '_';
                        }
                    }

                    string trueLabel =
                        base + "_true";

                    string endLabel =
                        base + "_end";

                    switch (inst.opcode)
                    {
                        case IROpcode::CMP_EQ:
                            out << "    je "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_NE:
                            out << "    jne "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_LT:
                            out << "    jl "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_LE:
                            out << "    jle "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_GT:
                            out << "    jg "
                                << trueLabel
                                << "\n";
                            break;

                        case IROpcode::CMP_GE:
                            out << "    jge "
                                << trueLabel
                                << "\n";
                            break;

                        default:
                            break;
                    }

                    out << "    mov eax, 0\n";

                    out
                        << "    jmp "
                        << endLabel
                        << "\n";

                    out
                        << trueLabel
                        << ":\n";

                    out << "    mov eax, 1\n";

                    out
                        << endLabel
                        << ":\n";

                    int offset =
                        getOffset(inst.result);

                    out
                        << "    mov DWORD PTR [rbp"
                        << offset
                        << "], eax\n";

                    break;
                }


                // =================================================
                // LABEL
                // =================================================

                
                case IROpcode::ARRAY_DECL:
                case IROpcode::ALLOC:
                case IROpcode::GLOBAL_DECL:
                case IROpcode::STRING_DECL:
                {
                    // Storage is reserved in the function prologue
                    // or emitted in the data section.
                    break;
                }

                case IROpcode::ADDRESS:
                {
                    emitArrayAddress(
                        out,
                        inst.operand1,
                        inst.operand2,
                        "rax");

                    storeAddress(
                        out,
                        inst.result,
                        "rax");

                    break;
                }

                case IROpcode::PTR_ADDRESS:
                {
                    emitPointerAddress(out, inst);
                    break;
                }

                case IROpcode::COPY_OBJECT:
                {
                    emitObjectCopy(out, inst);
                    break;
                }

                case IROpcode::FUNC_ADDR:
                {
                    emitFunctionAddress(out, inst);
                    break;
                }

                case IROpcode::CAST:
                {
                    emitCast(out, inst);
                    break;
                }

                case IROpcode::LOAD:
                {
                    emitLoad(out, inst);
                    break;
                }

                case IROpcode::STORE:
                {
                    emitStore(out, inst);
                    break;
                }

case IROpcode::LABEL:
                {
                    out << inst.label << ":\n";
                    break;
                }


                // =================================================
                // JUMP
                // =================================================

                case IROpcode::JUMP:
                {
                    out
                        << "    jmp "
                        << inst.label
                        << "\n";

                    break;
                }


                // =================================================
                // JUMP_IF_FALSE
                // =================================================

                case IROpcode::JUMP_IF_FALSE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out << "    pxor xmm1, xmm1\n";
                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";
                        out << "    je " << inst.label << "\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    cmp eax, 0\n";

                    out
                        << "    je "
                        << inst.label
                        << "\n";

                    break;
                }


                // =================================================
                // JUMP_IF_TRUE
                // =================================================

                case IROpcode::JUMP_IF_TRUE:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out << "    pxor xmm1, xmm1\n";
                        out << "    ucomis"
                            << (isDoubleType(inst.valueType) ? "d" : "s")
                            << " xmm0, xmm1\n";
                        out << "    jne " << inst.label << "\n";

                        break;
                    }

                    emitOperand(
                        out,
                        inst.operand1,
                        "eax"
                    );

                    out << "    cmp eax, 0\n";

                    out
                        << "    jne "
                        << inst.label
                        << "\n";

                    break;
                }


                // =================================================
                // Direct conditional branches
                // =================================================

                case IROpcode::JUMP_IF_EQ:
                case IROpcode::JUMP_IF_NE:
                case IROpcode::JUMP_IF_LT:
                case IROpcode::JUMP_IF_LE:
                case IROpcode::JUMP_IF_GT:
                case IROpcode::JUMP_IF_GE:
                {
                    emitComparisonJump(
                        out,
                        inst.opcode,
                        inst.operand1,
                        inst.operand2,
                        inst.label,
                        inst.valueType
                    );

                    break;
                }


                // =================================================
                // RETURN
                // =================================================

                case IROpcode::RETURN:
                {
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatOperand(
                            out,
                            inst.operand1,
                            inst.valueType,
                            "xmm0");

                        out
                            << "    jmp "
                            << currentFunctionExit
                            << "\n";

                        break;
                    }

                    if (!inst.operand1.empty())
                    {
                        if (pointerVars.count(inst.operand1))
                        {
                            if (isNumber(inst.operand1))
                            {
                                out << "    mov rax, " << inst.operand1 << "\n";
                            }
                            else
                            {
                                int offset = getOffset(inst.operand1);
                                out << "    mov rax, QWORD PTR [rbp" << offset << "]\n";
                            }
                        }
                        else
                        {
                            emitOperand(
                                out,
                                inst.operand1,
                                "eax"
                            );
                        }
                    }
                    else
                    {
                        out << "    xor eax, eax\n";
                    }

                    out
                        << "    jmp "
                        << currentFunctionExit
                        << "\n";

                    break;
                }


                // =================================================
                // FUNCTION_END
                // =================================================

                case IROpcode::FUNCTION_END:
                case IROpcode::PHI:
                {
                    break;
                }

                // ====================================================
                // FUNCTION ARGUMENT
                // ====================================================

                case IROpcode::ARG:
                {
                    // Defer loading the argument register until the
                    // CALL instruction.  Evaluating another call in a
                    // later argument would otherwise clobber registers
                    // that were already set up.
                    pendingArguments.push_back(inst.operand1);
                    pendingArgumentTypes.push_back(
                        inst.valueType.empty() ? "int" : inst.valueType);

                    ++argumentIndex;
                    break;
                }

                // ====================================================
                // FUNCTION CALL
                // ====================================================

                case IROpcode::CALL:
                {
                    int argCount = 0;

                    try
                    {
                        argCount = std::stoi(inst.operand1);
                    }
                    catch (...)
                    {
                        argCount = 0;
                    }

                    if (argCount < 0)
                        argCount = 0;

                    if (static_cast<size_t>(argCount) > pendingArguments.size())
                        argCount = static_cast<int>(pendingArguments.size());

                    if (argCount > 6)
                    {
                        cerr
                            << "Code generation error: "
                            << "function calls with more than 6 arguments "
                            << "are not supported yet.\n";

                        out.close();
                        return false;
                    }

                    // Load the deferred argument registers now that
                    // all argument expressions have been evaluated.
                    // Only the last argCount entries belong to this
                    // call, which keeps nested calls correct.
                    size_t argStart =
                        pendingArguments.size() - static_cast<size_t>(argCount);

                    int intArgIndex = 0;
                    int floatArgIndex = 0;

                    std::vector<std::string> declaredParameters;

                    auto parameterIt =
                        functionParameterTypes.find(inst.label);

                    if (parameterIt != functionParameterTypes.end())
                    {
                        declaredParameters = parameterIt->second;
                    }

                    for (size_t i = argStart; i < pendingArguments.size(); ++i)
                    {
                        std::string argumentType =
                            i < pendingArgumentTypes.size()
                                ? pendingArgumentTypes[i]
                                : std::string("int");

                        size_t position = i - argStart;

                        std::string declaredType =
                            position < declaredParameters.size()
                                ? declaredParameters[position]
                                : std::string();

                        if (isFloatingType(argumentType))
                        {
                            bool promoteToDouble =
                                !isDoubleType(argumentType) &&
                                (declaredType.empty() ||
                                 isDoubleType(declaredType));

                            bool narrowToFloat =
                                isDoubleType(argumentType) &&
                                isFloatingType(declaredType) &&
                                !isDoubleType(declaredType);

                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                floatArgIndex++,
                                promoteToDouble,
                                narrowToFloat);
                        }
                        else
                        {
                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                intArgIndex++);
                        }
                    }

                    pendingArguments.resize(argStart);
                    pendingArgumentTypes.resize(argStart);

                    // System V ABI: AL holds the number of vector
                    // registers used for variadic calls.
                    out << "    mov eax, " << floatArgIndex << "\n";

                    out << "    call "
                        << inst.label
                        << "\n";

                    // Return value is in XMM0 or RAX/EAX.
                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");
                    }
                    else
                    {
                        int offset = getOffset(inst.result);
                        if (pointerVars.count(inst.result))
                        {
                            out << "    mov QWORD PTR [rbp"
                                << offset
                                << "], rax\n";
                        }
                        else
                        {
                            out << "    mov DWORD PTR [rbp"
                                << offset
                                << "], eax\n";
                        }
                    }

                    // Ready for the next call.
                    argumentIndex = 0;

                    break;
                }

                case IROpcode::CALL_INDIRECT:
                {
                    int argCount = 0;

                    try
                    {
                        argCount = std::stoi(inst.operand1);
                    }
                    catch (...)
                    {
                        argCount = 0;
                    }

                    if (argCount < 0)
                        argCount = 0;

                    if (static_cast<size_t>(argCount) > pendingArguments.size())
                        argCount = static_cast<int>(pendingArguments.size());

                    if (argCount > 6)
                    {
                        cerr
                            << "Code generation error: "
                            << "function calls with more than 6 arguments "
                            << "are not supported yet.\n";

                        out.close();
                        return false;
                    }

                    size_t argStart =
                        pendingArguments.size() - static_cast<size_t>(argCount);

                    int intArgIndex = 0;
                    int floatArgIndex = 0;

                    std::vector<std::string> declaredParameters;

                    auto parameterIt =
                        functionParameterTypes.find(inst.label);

                    if (parameterIt != functionParameterTypes.end())
                    {
                        declaredParameters = parameterIt->second;
                    }

                    for (size_t i = argStart; i < pendingArguments.size(); ++i)
                    {
                        std::string argumentType =
                            i < pendingArgumentTypes.size()
                                ? pendingArgumentTypes[i]
                                : std::string("int");

                        size_t position = i - argStart;

                        std::string declaredType =
                            position < declaredParameters.size()
                                ? declaredParameters[position]
                                : std::string();

                        if (isFloatingType(argumentType))
                        {
                            bool promoteToDouble =
                                !isDoubleType(argumentType) &&
                                (declaredType.empty() ||
                                 isDoubleType(declaredType));

                            bool narrowToFloat =
                                isDoubleType(argumentType) &&
                                isFloatingType(declaredType) &&
                                !isDoubleType(declaredType);

                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                floatArgIndex++,
                                promoteToDouble,
                                narrowToFloat);
                        }
                        else
                        {
                            emitCallArgument(
                                out,
                                pendingArguments[i],
                                argumentType,
                                intArgIndex++);
                        }
                    }

                    pendingArguments.resize(argStart);
                    pendingArgumentTypes.resize(argStart);

                    out << "    mov eax, " << floatArgIndex << "\n";

                    if (isNumber(inst.operand2))
                    {
                        out << "    mov rax, " << inst.operand2 << "\n";
                    }
                    else if (isGlobalName(inst.operand2))
                    {
                        emitGlobalLoad(out, inst.operand2, "rax");
                    }
                    else
                    {
                        int calleeOffset = getOffset(inst.operand2);
                        out << "    mov rax, QWORD PTR [rbp"
                            << calleeOffset
                            << "]\n";
                    }

                    out << "    call rax\n";

                    if (isFloatingType(inst.valueType))
                    {
                        emitFloatStore(
                            out,
                            inst.result,
                            inst.valueType,
                            "xmm0");
                    }
                    else
                    {
                        int offset = getOffset(inst.result);
                        if (pointerVars.count(inst.result))
                        {
                            out << "    mov QWORD PTR [rbp"
                                << offset
                                << "], rax\n";
                        }
                        else
                        {
                            out << "    mov DWORD PTR [rbp"
                                << offset
                                << "], eax\n";
                        }
                    }

                    argumentIndex = 0;

                    break;
                }
            }
        }


        // --------------------------------------------------------
        // Function epilogue
        // --------------------------------------------------------

        emitFunctionEpilogue(out);

        insideFunction = false;
    }


    // ========================================================
    // GNU-stack note
    // ========================================================

    out
        << ".section .note.GNU-stack,\"\",@progbits\n";


    out.close();

    return true;
}