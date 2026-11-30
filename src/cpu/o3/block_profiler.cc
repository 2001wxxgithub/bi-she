#include "cpu/o3/block_profiler.hh"
#include "cpu/o3/cpu.hh"  // 包含 CPU 头文件以访问 numCycles
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <vector>
#include <cstdio>
#include <memory>
#include <array>

namespace gem5 {

std::string execCmd(const std::string& cmd) {
    std::array<char, 128> buffer;
    std::string result;
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), pclose);
    if (!pipe) return "";
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        result += buffer.data();
    }
    return result;
}

// 修改构造函数
BlockProfiler::BlockProfiler(o3::CPU* cpu_ptr)
    : cpu(cpu_ptr)
{
}

Addr BlockProfiler::getFunctionAddr(const std::string& funcName) {
    std::cerr << "Looking for function: '" << funcName << "'" << std::endl;
    std::string cmd = "readelf -s " + elfFilePath + " | grep ' " + funcName + "$' | awk '{print $2}'";
    std::string output = execCmd(cmd);
    if (!output.empty()) {
        return std::stoull(output, nullptr, 16);
    }
    return 0;
}

Addr BlockProfiler::autoDetectBaseOffset() {
    if (blockTable.empty() || elfFilePath.empty()) return 0;
    
    Addr global_min_offset = blockTable.begin()->first;
    std::string first_func = blockTable.begin()->second.functionName;
    
    for (const auto& [offset, entry] : blockTable) {
        if (entry.functionName == first_func && offset < global_min_offset) {
            global_min_offset = offset;
        }
    }
    
    Addr elfAddr = getFunctionAddr(first_func);
    if (elfAddr == 0) return 0;
    
    Addr base_offset = elfAddr - global_min_offset;
    return base_offset;
}

void BlockProfiler::loadFromCSV(const std::string& filename) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "BlockProfiler: Cannot open " << filename << std::endl;
        return;
    }
    
    std::string line;
    std::getline(file, line);
    
    while (std::getline(file, line)) {
        std::stringstream ss(line);
        std::string token;
        std::vector<std::string> cols;
        
        while (std::getline(ss, token, ',')) {
            cols.push_back(token);
        }
        if (cols.size() < 15) continue;
        
        if (targetIsArm) {
            if (cols[7].find("N/A") != std::string::npos) continue;
        } else {
            if (cols[10].find("N/A") != std::string::npos) continue;
        }
        
        try {
            std::string functionName = cols[0]; 
            Addr armFuncStart = std::stoull(cols[1], nullptr, 16);
            Addr armFuncEnd = std::stoull(cols[2], nullptr, 16);
            Addr riscvFuncStart = std::stoull(cols[3], nullptr, 16);
            Addr riscvFuncEnd = std::stoull(cols[4], nullptr, 16);

            Addr armStart = std::stoull(cols[5], nullptr, 16);
            Addr armEnd = std::stoull(cols[6], nullptr, 16);
            uint64_t armId = std::stoull(cols[7], nullptr, 16);
            uint64_t armIRId = std::stoull(cols[13], nullptr, 10);
            
            Addr riscvStart = std::stoull(cols[8], nullptr, 16);
            Addr riscvEnd = std::stoull(cols[9], nullptr, 16);
            uint64_t riscvId = std::stoull(cols[10], nullptr, 16);
            uint64_t riscvIRId = std::stoull(cols[14], nullptr, 10);
            
            Addr myFuncStart = targetIsArm ? armFuncStart : riscvFuncStart;
            Addr myFuncEnd = targetIsArm ? armFuncEnd : riscvFuncEnd;
            Addr myStart = targetIsArm ? armStart : riscvStart;
            Addr myEnd = targetIsArm ? armEnd : riscvEnd;
            Addr otherStart = targetIsArm ? riscvStart : armStart;
            Addr otherEnd = targetIsArm ? riscvEnd : armEnd;
            uint64_t blockId = targetIsArm ? armId : riscvId;
            uint64_t IRId = targetIsArm ? armIRId : riscvIRId;
            
            blockTable[myStart] = BlockEntry(blockId, myStart, myEnd, 
                                             otherStart, otherEnd,
                                             functionName, myFuncStart, myFuncEnd, IRId);
            auto fit = funcTable.find(functionName);
            if (fit == funcTable.end()) {
                funcTable[functionName] = FuncEntry(functionName, myFuncStart, myFuncEnd);
            }
        } catch (...) {
            continue;
        }
    }
    
    std::cout << "BlockProfiler: Loaded " << blockTable.size() 
              << " blocks for " << (targetIsArm ? "ARM" : "RISC-V") << std::endl;
}

BlockEntry* BlockProfiler::findBlockByStartPC(Addr pc) {
    auto it = blockTable.find(pc);
    return (it != blockTable.end()) ? &(it->second) : nullptr;
}

// 修改：使用 cycle 而不是 tick
void BlockProfiler::startBlock(BlockEntry* block, uint64_t cycle) {
    if (current.active) {
        abortCurrent();
    }
    current.block = block;
    // current.f_startCycle = (current.f_startCycle == 0) ? cycle : current.f_startCycle;   //只赋值一次，即记录这个block最早进入的时间
    current.startCycle = cycle;  // 记录 cycle
    current.active = true;
}

// 修改：使用 cycle 而不是 tick
void BlockProfiler::endBlock(uint64_t cycle) {
    if (!current.active || !current.block) return;
    
    uint64_t cycles = cycle - current.startCycle;  // 计算 cycle 差值
    current.block->execCount++;
    current.block->totalCycles += cycles;
    
    if (cycles > 1000) {
        current.block->longExecCount++;
    }
    
    current.active = false;
    current.block = nullptr;
}

void BlockProfiler::abortCurrent() {
    current.active = false;
    current.block = nullptr;
}

// 修改：获取当前 CPU cycle
void BlockProfiler::onCommit(Addr pc, Tick tick, bool isBranch, bool isFault, bool commit_success) {
    // ✅ 关键修改：获取 CPU cycle count 而不是使用 tick
    uint64_t currentCycle = cpu->baseStats.numCycles.value();
    
    Addr adjusted_pc = pc - base_offset;
    static Addr last_pc = 0;
    
    BlockEntry* newBlock = findBlockByStartPC(adjusted_pc);
    if (newBlock) {
        std::cerr << ">>> FOUND BLOCK: adjusted_pc=0x" << std::hex << adjusted_pc 
                  << ">>> FOUND BLOCK: system_pc=0x" << std::hex << pc 
                  << " cycle=" << std::dec << currentCycle << std::hex << std::endl;
        startBlock(newBlock, currentCycle);  // 传入 cycle
        last_pc = 0;
    }
    
    if (!current.active) return;
    
    if (current.active && current.block) {
        if (isFault) {
            abortCurrent();
            return;
        }
        
        if (last_pc != 0 && !isBranch) {
            Addr arm_next = last_pc + 4;
            Addr riscv_next = last_pc + 2;
            if (adjusted_pc != arm_next && adjusted_pc != riscv_next && adjusted_pc != last_pc) {
                std::cerr << "ABNORMAL JUMP: 0x" << std::hex << last_pc 
                          << " adjusted_pc=0x" << adjusted_pc << std::endl;
                abortCurrent();
                last_pc = 0;
                return;
            }
        }
        last_pc = adjusted_pc;
    }
    
    // 检查是否结束
    if ((adjusted_pc == current.block->endPC || ((current.active || current.block) && isBranch))&& commit_success) { //根据block统计
        std::cerr << " -> Block END! adjusted_pc=0x" << std::hex << adjusted_pc
                  << " cycle=" << std::dec << currentCycle 
                  << " cycles=" << (currentCycle - current.startCycle) << std::hex << std::endl;
        endBlock(currentCycle);  // 传入 cycle
    }
}

void BlockProfiler::dumpStats(std::ostream& out) {
    const char* myArch = targetIsArm ? "ARM" : "RISCV";
    const char* otherArch = targetIsArm ? "RISCV" : "ARM";
    
    out << "FunctionName,FuncStartPC,FuncEndPC,"
        << "BlockID," << myArch << "IRID," << myArch << "_StartPC," << myArch << "_EndPC,"
        << otherArch << "_StartPC," << otherArch << "_EndPC,"
        << "ExecCount,TotalCycles,AvgCycles,LongExecCount,StartCyc,EndCyc\n";
    
    for (const auto& [pc, e] : blockTable) {
        uint64_t avg = e.execCount > 0 ? e.totalCycles / e.execCount : 0;
        out << e.functionName << ","
            << "0x" << std::hex << e.funcStartPC << std::dec << ","
            << "0x" << std::hex << e.funcEndPC << std::dec << ","
            << e.blockId << ","
            << e.IRId << ","
            << "0x" << std::hex << e.startPC << std::dec << ","
            << "0x" << std::hex << e.endPC << std::dec << ","
            << "0x" << std::hex << e.otherStartPC << std::dec << ","
            << "0x" << std::hex << e.otherEndPC << std::dec << ","
            << e.execCount << "," << e.totalCycles << "," 
            << avg << "," << e.longExecCount "\n";
    }
}

void BlockProfiler::dumpStats(const std::string& filename) {
    std::ofstream out(filename);
    if (!out.is_open()) {
        std::cerr << "BlockProfiler: Cannot write " << filename << std::endl;
        return;
    }
    dumpStats(out);
}

} // namespace gem5