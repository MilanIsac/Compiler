#include "cfg.h"

#include <algorithm>
#include <iomanip>
#include <queue>
#include <sstream>

// ============================================================
// Helper: format opcode to string for visualization and printing
// ============================================================

static std::string opcodeToString(IROpcode op)
{
    switch (op)
    {
        case IROpcode::ASSIGN:         return "=";
        case IROpcode::ARRAY_DECL:     return "ARRAY_DECL";
        case IROpcode::GLOBAL_DECL:    return "GLOBAL_DECL";
        case IROpcode::STRING_DECL:    return "STRING_DECL";
        case IROpcode::ADDRESS:        return "ADDRESS";
        case IROpcode::LOAD:           return "LOAD";
        case IROpcode::STORE:          return "STORE";
        case IROpcode::ADD:            return "+";
        case IROpcode::SUB:            return "-";
        case IROpcode::MUL:            return "*";
        case IROpcode::DIV:            return "/";
        case IROpcode::MOD:            return "%";
        case IROpcode::BIT_AND:        return "&";
        case IROpcode::BIT_OR:         return "|";
        case IROpcode::BIT_XOR:        return "^";
        case IROpcode::SHL:            return "<<";
        case IROpcode::SHR:            return ">>";
        case IROpcode::NEG:            return "NEG";
        case IROpcode::CMP_EQ:         return "==";
        case IROpcode::CMP_NE:         return "!=";
        case IROpcode::CMP_LT:         return "<";
        case IROpcode::CMP_LE:         return "<=";
        case IROpcode::CMP_GT:         return ">";
        case IROpcode::CMP_GE:         return ">=";
        case IROpcode::LABEL:          return "LABEL";
        case IROpcode::JUMP:           return "JUMP";
        case IROpcode::JUMP_IF_FALSE:  return "JUMP_IF_FALSE";
        case IROpcode::JUMP_IF_TRUE:   return "JUMP_IF_TRUE";
        case IROpcode::JUMP_IF_EQ:     return "JUMP_IF_EQ";
        case IROpcode::JUMP_IF_NE:     return "JUMP_IF_NE";
        case IROpcode::JUMP_IF_LT:     return "JUMP_IF_LT";
        case IROpcode::JUMP_IF_LE:     return "JUMP_IF_LE";
        case IROpcode::JUMP_IF_GT:     return "JUMP_IF_GT";
        case IROpcode::JUMP_IF_GE:     return "JUMP_IF_GE";
        case IROpcode::FUNCTION_BEGIN: return "FUNCTION_BEGIN";
        case IROpcode::PARAM:          return "PARAM";
        case IROpcode::FUNCTION_END:   return "FUNCTION_END";
        case IROpcode::ARG:            return "ARG";
        case IROpcode::CALL:           return "CALL";
        case IROpcode::RETURN:         return "RETURN";
        case IROpcode::PHI:            return "PHI";
        default:                       return "UNKNOWN";
    }
}

static std::string formatInstruction(const IRInstruction& inst)
{
    std::ostringstream ss;
    switch (inst.opcode)
    {
        case IROpcode::ASSIGN:
            ss << inst.result << " = " << inst.operand1;
            break;
        case IROpcode::ARRAY_DECL:
            ss << "ARRAY_DECL " << inst.result << ", " << inst.operand1;
            break;
        case IROpcode::GLOBAL_DECL:
            ss << "GLOBAL_DECL " << inst.result << " : " << inst.operand1
               << ", size " << inst.operand2;
            if (!inst.label.empty()) ss << ", init " << inst.label;
            break;
        case IROpcode::STRING_DECL:
            ss << "STRING_DECL " << inst.result << ", size " << inst.operand2;
            break;
        case IROpcode::ADDRESS:
            ss << inst.result << " = ADDRESS " << inst.operand1;
            if (!inst.operand2.empty()) ss << ", " << inst.operand2;
            break;
        case IROpcode::LOAD:
            ss << inst.result << " = LOAD " << inst.operand1;
            break;
        case IROpcode::STORE:
            ss << "STORE " << inst.operand1 << ", " << inst.operand2;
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
            ss << inst.result << " = " << inst.operand1 << " "
               << opcodeToString(inst.opcode) << " " << inst.operand2;
            break;
        case IROpcode::NEG:
            ss << inst.result << " = NEG " << inst.operand1;
            break;
        case IROpcode::LABEL:
            ss << inst.label << ":";
            break;
        case IROpcode::JUMP:
            ss << "JUMP " << inst.label;
            break;
        case IROpcode::JUMP_IF_FALSE:
            ss << "JUMP_IF_FALSE " << inst.operand1 << ", " << inst.label;
            break;
        case IROpcode::JUMP_IF_TRUE:
            ss << "JUMP_IF_TRUE " << inst.operand1 << ", " << inst.label;
            break;
        case IROpcode::JUMP_IF_EQ:
        case IROpcode::JUMP_IF_NE:
        case IROpcode::JUMP_IF_LT:
        case IROpcode::JUMP_IF_LE:
        case IROpcode::JUMP_IF_GT:
        case IROpcode::JUMP_IF_GE:
            ss << opcodeToString(inst.opcode) << " " << inst.operand1 << ", "
               << inst.operand2 << ", " << inst.label;
            break;
        case IROpcode::FUNCTION_BEGIN:
            ss << "FUNCTION_BEGIN " << inst.result << " : " << inst.operand1;
            break;
        case IROpcode::PARAM:
            ss << "PARAM " << inst.result << " : " << inst.operand1;
            break;
        case IROpcode::FUNCTION_END:
            ss << "FUNCTION_END " << inst.result;
            break;
        case IROpcode::ARG:
            ss << "ARG " << inst.operand1;
            break;
        case IROpcode::CALL:
            if (!inst.result.empty()) ss << inst.result << " = ";
            ss << "CALL " << inst.label << ", " << inst.operand1;
            break;
        case IROpcode::RETURN:
            ss << "RETURN " << inst.operand1;
            break;
        case IROpcode::PHI:
            ss << inst.result << " = PHI " << inst.operand1;
            if (!inst.operand2.empty()) ss << ", " << inst.operand2;
            break;
        default:
            ss << opcodeToString(inst.opcode);
            break;
    }
    return ss.str();
}

// ============================================================
// BasicBlock Implementation
// ============================================================

BasicBlock::BasicBlock(int id, const std::string& label)
    : id(id),
      label(label.empty() ? ("B" + std::to_string(id)) : label),
      idom(nullptr)
{
}

void BasicBlock::addSuccessor(BasicBlock* succ)
{
    if (!succ) return;
    for (BasicBlock* s : successors)
    {
        if (s == succ) return;
    }
    successors.push_back(succ);
    succ->addPredecessor(this);
}

void BasicBlock::addPredecessor(BasicBlock* pred)
{
    if (!pred) return;
    for (BasicBlock* p : predecessors)
    {
        if (p == pred) return;
    }
    predecessors.push_back(pred);
}

void BasicBlock::removeSuccessor(BasicBlock* succ)
{
    if (!succ) return;
    auto it = std::find(successors.begin(), successors.end(), succ);
    if (it != successors.end())
    {
        successors.erase(it);
        succ->removePredecessor(this);
    }
}

void BasicBlock::removePredecessor(BasicBlock* pred)
{
    if (!pred) return;
    auto it = std::find(predecessors.begin(), predecessors.end(), pred);
    if (it != predecessors.end())
    {
        predecessors.erase(it);
    }
}

bool BasicBlock::hasPhi() const
{
    return !phis.empty();
}

bool BasicBlock::isTerminated() const
{
    if (instructions.empty()) return false;
    IROpcode op = instructions.back().opcode;
    return op == IROpcode::JUMP ||
           op == IROpcode::JUMP_IF_FALSE ||
           op == IROpcode::JUMP_IF_TRUE ||
           op == IROpcode::JUMP_IF_EQ ||
           op == IROpcode::JUMP_IF_NE ||
           op == IROpcode::JUMP_IF_LT ||
           op == IROpcode::JUMP_IF_LE ||
           op == IROpcode::JUMP_IF_GT ||
           op == IROpcode::JUMP_IF_GE ||
           op == IROpcode::RETURN ||
           op == IROpcode::FUNCTION_END;
}

// ============================================================
// ControlFlowGraph Constructors
// ============================================================

ControlFlowGraph::ControlFlowGraph()
    : name("main"), returnType("int"), entry(nullptr)
{
}

ControlFlowGraph::ControlFlowGraph(const std::string& name)
    : name(name), returnType("int"), entry(nullptr)
{
}

// ============================================================
// Helper: Check instruction branch / jump characteristics
// ============================================================

static bool isConditionalBranch(IROpcode op)
{
    return op == IROpcode::JUMP_IF_FALSE ||
           op == IROpcode::JUMP_IF_TRUE ||
           op == IROpcode::JUMP_IF_EQ ||
           op == IROpcode::JUMP_IF_NE ||
           op == IROpcode::JUMP_IF_LT ||
           op == IROpcode::JUMP_IF_LE ||
           op == IROpcode::JUMP_IF_GT ||
           op == IROpcode::JUMP_IF_GE;
}

static bool isUnconditionalJump(IROpcode op)
{
    return op == IROpcode::JUMP;
}

static bool isTerminalOp(IROpcode op)
{
    return op == IROpcode::RETURN ||
           op == IROpcode::FUNCTION_END;
}

// ============================================================
// ControlFlowGraph::build
//
// Identifies basic blocks from linear IR using leader analysis,
// and constructs the directed control flow graph.
// ============================================================

ControlFlowGraph ControlFlowGraph::build(
    const std::string& functionName,
    const std::string& returnType,
    const std::vector<std::pair<std::string, std::string>>& params,
    const std::vector<IRInstruction>& instructions
)
{
    ControlFlowGraph cfg(functionName);
    cfg.returnType = returnType;
    cfg.parameters = params;

    if (instructions.empty())
    {
        auto block = std::make_unique<BasicBlock>(0, "entry");
        cfg.entry = block.get();
        cfg.blocks.push_back(std::move(block));
        return cfg;
    }

    size_t n = instructions.size();
    std::vector<bool> isLeader(n, false);

    // Leader rule 1: First instruction is a leader.
    isLeader[0] = true;

    // Leader rule 2: Target of any jump or branch is a leader (LABEL instruction).
    // Leader rule 3: Any instruction immediately following a jump or return is a leader.
    for (size_t i = 0; i < n; ++i)
    {
        const auto& inst = instructions[i];

        if (inst.opcode == IROpcode::LABEL)
        {
            isLeader[i] = true;
        }

        if (isConditionalBranch(inst.opcode) ||
            isUnconditionalJump(inst.opcode) ||
            isTerminalOp(inst.opcode))
        {
            if (i + 1 < n)
            {
                isLeader[i + 1] = true;
            }
        }
    }

    // Partition instructions into basic blocks based on leaders
    std::unordered_map<std::string, BasicBlock*> labelToBlock;
    int blockId = 0;

    for (size_t i = 0; i < n; )
    {
        size_t start = i;
        size_t end = start + 1;
        while (end < n && !isLeader[end])
        {
            ++end;
        }

        std::string blockLabel;
        if (instructions[start].opcode == IROpcode::LABEL)
        {
            blockLabel = instructions[start].label;
        }
        else if (blockId == 0)
        {
            blockLabel = "entry";
        }
        else
        {
            blockLabel = "B" + std::to_string(blockId);
        }

        auto block = std::make_unique<BasicBlock>(blockId, blockLabel);

        for (size_t k = start; k < end; ++k)
        {
            block->instructions.push_back(instructions[k]);
            if (instructions[k].opcode == IROpcode::LABEL && !instructions[k].label.empty())
            {
                labelToBlock[instructions[k].label] = block.get();
            }
        }

        labelToBlock[block->label] = block.get();
        cfg.blocks.push_back(std::move(block));
        ++blockId;

        i = end;
    }

    if (!cfg.blocks.empty())
    {
        cfg.entry = cfg.blocks[0].get();
    }

    // Connect edges between basic blocks
    for (size_t bIdx = 0; bIdx < cfg.blocks.size(); ++bIdx)
    {
        BasicBlock* curr = cfg.blocks[bIdx].get();
        if (curr->instructions.empty())
        {
            if (bIdx + 1 < cfg.blocks.size())
            {
                curr->addSuccessor(cfg.blocks[bIdx + 1].get());
            }
            continue;
        }

        const auto& last = curr->instructions.back();

        if (isUnconditionalJump(last.opcode))
        {
            auto it = labelToBlock.find(last.label);
            if (it != labelToBlock.end())
            {
                curr->addSuccessor(it->second);
            }
        }
        else if (isConditionalBranch(last.opcode))
        {
            // Taken branch edge
            auto it = labelToBlock.find(last.label);
            if (it != labelToBlock.end())
            {
                curr->addSuccessor(it->second);
            }
            // Fallthrough edge
            if (bIdx + 1 < cfg.blocks.size())
            {
                curr->addSuccessor(cfg.blocks[bIdx + 1].get());
            }
        }
        else if (isTerminalOp(last.opcode))
        {
            // Exits function, no successors
        }
        else
        {
            // Normal sequential fallthrough
            if (bIdx + 1 < cfg.blocks.size())
            {
                curr->addSuccessor(cfg.blocks[bIdx + 1].get());
            }
        }
    }

    return cfg;
}

// ============================================================
// ControlFlowGraph::buildAll
// ============================================================

std::vector<ControlFlowGraph> ControlFlowGraph::buildAll(
    const std::vector<IRInstruction>& programIR
)
{
    std::vector<ControlFlowGraph> result;

    std::vector<IRInstruction> mainIR;
    std::string currentFuncName;
    std::string currentFuncRet = "void";
    std::vector<std::pair<std::string, std::string>> currentParams;
    std::vector<IRInstruction> currentFuncIR;
    bool inFunc = false;

    for (const auto& inst : programIR)
    {
        if (inst.opcode == IROpcode::FUNCTION_BEGIN)
        {
            inFunc = true;
            currentFuncName = inst.result;
            currentFuncRet = inst.operand1.empty() ? "int" : inst.operand1;
            currentParams.clear();
            currentFuncIR.clear();
            continue;
        }

        if (inst.opcode == IROpcode::FUNCTION_END)
        {
            if (inFunc)
            {
                ControlFlowGraph cfg = ControlFlowGraph::build(
                    currentFuncName,
                    currentFuncRet,
                    currentParams,
                    currentFuncIR
                );
                cfg.computeDominance();
                result.push_back(std::move(cfg));
                inFunc = false;
                currentFuncIR.clear();
            }
            continue;
        }

        if (inFunc)
        {
            if (inst.opcode == IROpcode::PARAM)
            {
                currentParams.push_back({inst.result, inst.operand1});
            }
            currentFuncIR.push_back(inst);
        }
        else
        {
            mainIR.push_back(inst);
        }
    }

    if (!mainIR.empty())
    {
        ControlFlowGraph mainCfg = ControlFlowGraph::build(
            "main",
            "int",
            {},
            mainIR
        );
        mainCfg.computeDominance();
        result.push_back(std::move(mainCfg));
    }

    return result;
}

// ============================================================
// ControlFlowGraph::computeDominance
//
// Computes dominator sets, immediate dominators (idom),
// dominator tree children, and dominance frontiers (DF).
// ============================================================

void ControlFlowGraph::computeDominance()
{
    if (!entry || blocks.empty()) return;

    // Reset existing dominance information
    for (auto& b : blocks)
    {
        b->dominators.clear();
        b->idom = nullptr;
        b->domTreeChildren.clear();
        b->domFrontier.clear();
    }

    // Set of all blocks in CFG
    std::set<BasicBlock*> allBlocks;
    for (auto& b : blocks)
    {
        allBlocks.insert(b.get());
    }

    // Initialize: Dom(entry) = { entry }, Dom(other) = allBlocks
    entry->dominators.insert(entry);
    for (auto& b : blocks)
    {
        if (b.get() != entry)
        {
            b->dominators = allBlocks;
        }
    }

    // Dominators fixed-point iteration:
    // Dom(b) = { b } ∪ ( ∩ Dom(p) for p in Pred(b) )
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (auto& bPtr : blocks)
        {
            BasicBlock* b = bPtr.get();
            if (b == entry) continue;

            std::set<BasicBlock*> newDom;
            if (!b->predecessors.empty())
            {
                newDom = b->predecessors[0]->dominators;
                for (size_t i = 1; i < b->predecessors.size(); ++i)
                {
                    std::set<BasicBlock*> inter;
                    std::set_intersection(
                        newDom.begin(), newDom.end(),
                        b->predecessors[i]->dominators.begin(),
                        b->predecessors[i]->dominators.end(),
                        std::inserter(inter, inter.begin())
                    );
                    newDom = std::move(inter);
                }
            }
            newDom.insert(b);

            if (newDom != b->dominators)
            {
                b->dominators = std::move(newDom);
                changed = true;
            }
        }
    }

    // Compute immediate dominators (idom):
    // idom(b) is the unique d in StrictDom(b) which does not strictly dominate
    // any other node in StrictDom(b). Equivalently, d with max |Dom(d)|.
    for (auto& bPtr : blocks)
    {
        BasicBlock* b = bPtr.get();
        if (b == entry) continue;

        std::set<BasicBlock*> strictDoms = b->dominators;
        strictDoms.erase(b);

        BasicBlock* bestIdom = nullptr;
        for (BasicBlock* d : strictDoms)
        {
            if (!bestIdom || d->dominators.size() > bestIdom->dominators.size())
            {
                bestIdom = d;
            }
        }

        b->idom = bestIdom;
        if (bestIdom)
        {
            bestIdom->domTreeChildren.push_back(b);
        }
    }

    // Compute dominance frontiers:
    // For each node x with >= 2 predecessors:
    //   for each predecessor p of x:
    //     runner = p
    //     while runner != idom(x):
    //       runner->domFrontier.insert(x)
    //       runner = runner->idom
    for (auto& xPtr : blocks)
    {
        BasicBlock* x = xPtr.get();
        if (x->predecessors.size() >= 2)
        {
            for (BasicBlock* p : x->predecessors)
            {
                BasicBlock* runner = p;
                while (runner && runner != x->idom)
                {
                    runner->domFrontier.insert(x);
                    runner = runner->idom;
                }
            }
        }
    }
}

// ============================================================
// ControlFlowGraph::eliminateDeadBlocks
// ============================================================

bool ControlFlowGraph::eliminateDeadBlocks()
{
    if (!entry || blocks.empty()) return false;

    std::unordered_set<BasicBlock*> reachable;
    std::queue<BasicBlock*> q;

    reachable.insert(entry);
    q.push(entry);

    while (!q.empty())
    {
        BasicBlock* curr = q.front();
        q.pop();

        for (BasicBlock* succ : curr->successors)
        {
            if (reachable.insert(succ).second)
            {
                q.push(succ);
            }
        }
    }

    if (reachable.size() == blocks.size())
    {
        return false;
    }

    // Unlink unreachable blocks
    for (auto& b : blocks)
    {
        if (reachable.find(b.get()) == reachable.end())
        {
            for (BasicBlock* succ : b->successors)
            {
                succ->removePredecessor(b.get());
            }
            for (BasicBlock* pred : b->predecessors)
            {
                pred->removeSuccessor(b.get());
            }
        }
    }

    blocks.erase(
        std::remove_if(blocks.begin(), blocks.end(),
            [&](const std::unique_ptr<BasicBlock>& b) {
                return reachable.find(b.get()) == reachable.end();
            }),
        blocks.end()
    );

    computeDominance();
    return true;
}

// ============================================================
// ControlFlowGraph::toLinearIR
// ============================================================

std::vector<IRInstruction> ControlFlowGraph::toLinearIR() const
{
    std::vector<IRInstruction> linear;

    linear.push_back({
        IROpcode::FUNCTION_BEGIN,
        name,
        returnType,
        "",
        ""
    });

    for (const auto& param : parameters)
    {
        linear.push_back({
            IROpcode::PARAM,
            param.first,
            param.second,
            "",
            ""
        });
    }

    for (size_t i = 0; i < blocks.size(); ++i)
    {
        const auto& block = blocks[i];
        bool hasLabel = false;
        if (!block->instructions.empty() && block->instructions[0].opcode == IROpcode::LABEL)
        {
            hasLabel = true;
        }

        if (!hasLabel && (i > 0 || !block->predecessors.empty()))
        {
            linear.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                block->label
            });
        }

        for (const auto& inst : block->instructions)
        {
            linear.push_back(inst);
        }
    }

    linear.push_back({
        IROpcode::FUNCTION_END,
        name,
        "",
        "",
        ""
    });

    return linear;
}

// ============================================================
// ControlFlowGraph::toSSALinearIR
// ============================================================

std::vector<IRInstruction> ControlFlowGraph::toSSALinearIR() const
{
    std::vector<IRInstruction> linear;

    linear.push_back({
        IROpcode::FUNCTION_BEGIN,
        name,
        returnType,
        "",
        ""
    });

    for (const auto& param : parameters)
    {
        linear.push_back({
            IROpcode::PARAM,
            param.first,
            param.second,
            "",
            ""
        });
    }

    for (size_t i = 0; i < blocks.size(); ++i)
    {
        const auto& block = blocks[i];
        bool hasLabel = false;
        if (!block->instructions.empty() && block->instructions[0].opcode == IROpcode::LABEL)
        {
            hasLabel = true;
        }

        if (!hasLabel && (i > 0 || !block->predecessors.empty()))
        {
            linear.push_back({
                IROpcode::LABEL,
                "",
                "",
                "",
                block->label
            });
        }

        // Emit SSA Phi nodes first
        for (const auto& phi : block->phis)
        {
            std::string op1 = phi.incoming.empty() ? "" : phi.incoming[0].first;
            std::string op2 = phi.incoming.size() > 1 ? phi.incoming[1].first : "";
            linear.push_back({
                IROpcode::PHI,
                phi.result,
                op1,
                op2,
                ""
            });
        }

        for (const auto& inst : block->instructions)
        {
            linear.push_back(inst);
        }
    }

    linear.push_back({
        IROpcode::FUNCTION_END,
        name,
        "",
        "",
        ""
    });

    return linear;
}

// ============================================================
// ControlFlowGraph::print
// ============================================================

void ControlFlowGraph::print(std::ostream& out) const
{
    out << "\n============================================================\n";
    out << "CFG: " << name << " (return type: " << returnType << ")\n";
    out << "============================================================\n";

    if (blocks.empty())
    {
        out << "  (empty CFG)\n";
        return;
    }

    for (const auto& b : blocks)
    {
        out << "\nBlock " << b->label << " (id: " << b->id;
        if (b.get() == entry) out << ", entry";
        out << "):\n";

        // Predecessors
        out << "  Predecessors: ";
        if (b->predecessors.empty())
        {
            out << "(none)";
        }
        else
        {
            for (size_t i = 0; i < b->predecessors.size(); ++i)
            {
                if (i > 0) out << ", ";
                out << b->predecessors[i]->label;
            }
        }
        out << "\n";

        // Successors
        out << "  Successors:   ";
        if (b->successors.empty())
        {
            out << "(none)";
        }
        else
        {
            for (size_t i = 0; i < b->successors.size(); ++i)
            {
                if (i > 0) out << ", ";
                out << b->successors[i]->label;
            }
        }
        out << "\n";

        // SSA Phis if any
        if (!b->phis.empty())
        {
            out << "  Phi Nodes:\n";
            for (const auto& phi : b->phis)
            {
                out << "    " << phi.result << " = PHI(";
                for (size_t i = 0; i < phi.incoming.size(); ++i)
                {
                    if (i > 0) out << ", ";
                    out << "[" << phi.incoming[i].first << ", "
                        << (phi.incoming[i].second ? phi.incoming[i].second->label : "null") << "]";
                }
                out << ")\n";
            }
        }

        // Instructions
        out << "  Instructions:\n";
        if (b->instructions.empty())
        {
            out << "    (none)\n";
        }
        else
        {
            for (const auto& inst : b->instructions)
            {
                out << "    " << formatInstruction(inst) << "\n";
            }
        }
    }
    out << "\n============================================================\n";
}

// ============================================================
// ControlFlowGraph::printDominance
// ============================================================

void ControlFlowGraph::printDominance(std::ostream& out) const
{
    out << "\n============================================================\n";
    out << "Dominance Information for: " << name << "\n";
    out << "============================================================\n";

    for (const auto& b : blocks)
    {
        out << "\nBlock " << b->label << ":\n";

        out << "  Dominators:         { ";
        bool first = true;
        for (BasicBlock* dom : b->dominators)
        {
            if (!first) out << ", ";
            out << dom->label;
            first = false;
        }
        out << " }\n";

        out << "  Immediate Dominator: "
            << (b->idom ? b->idom->label : "(none)") << "\n";

        out << "  Dom Tree Children:  { ";
        first = true;
        for (BasicBlock* child : b->domTreeChildren)
        {
            if (!first) out << ", ";
            out << child->label;
            first = false;
        }
        out << " }\n";

        out << "  Dominance Frontier: { ";
        first = true;
        for (BasicBlock* df : b->domFrontier)
        {
            if (!first) out << ", ";
            out << df->label;
            first = false;
        }
        out << " }\n";
    }
    out << "\n============================================================\n";
}

// ============================================================
// ControlFlowGraph::toDot
//
// Outputs Graphviz DOT format for visual graph rendering.
// ============================================================

void ControlFlowGraph::toDot(std::ostream& out) const
{
    out << "digraph CFG_" << name << " {\n";
    out << "  rankdir=TB;\n";
    out << "  node [shape=record, fontname=\"Courier\", fontsize=10];\n";
    out << "  edge [fontname=\"Courier\", fontsize=9];\n\n";

    for (const auto& b : blocks)
    {
        out << "  " << b->label << " [label=\"{" << b->label;
        if (b.get() == entry) out << " (entry)";
        out << "|";

        for (const auto& phi : b->phis)
        {
            out << phi.result << " = PHI(...)&#92;l";
        }

        for (const auto& inst : b->instructions)
        {
            std::string text = formatInstruction(inst);
            // Escape special chars for DOT record labels
            std::string escaped;
            for (char c : text)
            {
                if (c == '"' || c == '\\' || c == '{' || c == '}' || c == '<' || c == '>' || c == '|')
                {
                    escaped += '\\';
                }
                escaped += c;
            }
            out << escaped << "\\l";
        }

        out << "}\"];\n";

        for (BasicBlock* succ : b->successors)
        {
            out << "  " << b->label << " -> " << succ->label << ";\n";
        }
    }

    out << "}\n";
}
