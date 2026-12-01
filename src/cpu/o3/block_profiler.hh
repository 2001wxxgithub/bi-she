#ifndef __CPU_O3_BLOCK_PROFILER_HH__
#define __CPU_O3_BLOCK_PROFILER_HH__

#include <cstdint>
#include <string>
#include <unordered_map>
#include <ostream>
#include "base/types.hh"

// 前置声明，避免循环包含
namespace gem5 {
namespace o3 {
class CPU;
}
}

namespace gem5 {

struct BlockEntry {
    uint64_t blockId;
    Addr startPC;
    Addr endPC;
    Addr otherStartPC;
    Addr otherEndPC;
    uint64_t IRId;
    std::string functionName;
    Addr funcStartPC;
    Addr funcEndPC;
    
    uint64_t execCount = 0;
    uint64_t totalCycles = 0;  // 现在是 CPU cycle，不是 tick
    uint64_t longExecCount = 0;
    
    BlockEntry() = default;
    BlockEntry(uint64_t id, Addr s, Addr e, Addr os, Addr oe)
        : blockId(id), startPC(s), endPC(e), otherStartPC(os), otherEndPC(oe) {}
    BlockEntry(uint64_t id, Addr s, Addr e, Addr os, Addr oe,
               const std::string& funcName, Addr funcStart, Addr funcEnd, uint64_t irid)
        : blockId(id), startPC(s), endPC(e), otherStartPC(os), otherEndPC(oe),
          functionName(funcName), funcStartPC(funcStart), funcEndPC(funcEnd), IRId(irid) {}
};
// struct FuncEntry {
//     // 函数标识
//     std::string functionName;
//     Addr funcStartPC;
//     Addr funcEndPC;
//     uint64_t execCount = 0;
//     uint64_t totalCycles = 0;

//     FuncEntry() = default;
//     FuncEntry(const std::string& name, Addr myStart, Addr myEnd,
//               Addr otherStart, Addr otherEnd)
//         : functionName(name), funcStartPC(myStart), funcEndPC(myEnd) {}
// };

class BlockProfiler {
  public:
    // 修改构造函数，传入 CPU 指针
    BlockProfiler(o3::CPU* cpu_ptr = nullptr);
    
    void setTargetISA(bool isArm) { targetIsArm = isArm; }
    void loadFromCSV(const std::string& filename);
    
    // 保持接口不变，内部使用 cycle 而不是 tick
    void onCommit(Addr pc, Tick tick, bool isBranch, bool isFault, bool commit_success);
    
    void dumpStats(std::ostream& out);
    void dumpStats(const std::string& filename);
    
    void setElfPath(const std::string& path) { elfFilePath = path; }
    Addr autoDetectBaseOffset();
    void setOffset(Addr offset) { base_offset = offset; }

  private:
    BlockEntry* findBlockByStartPC(Addr pc);
    
    // 修改：使用 cycle 而不是 tick
    void startBlock(BlockEntry* block, uint64_t cycle);
    void endBlock(uint64_t cycle);
    void abortCurrent();
    
    // Addr getFunctionAddr(const std::string& funcName);

    std::unordered_map<Addr, BlockEntry> blockTable;
    // std::unordered_map<std::string, FuncEntry> funcTable;

    // struct {
    // std::string name;
    // uint64_t startCycle = 0;
    // } currentFunc;

    struct {
        BlockEntry* block = nullptr;
        uint64_t startCycle = 0;  // 改为 cycle
        bool active = false;
    } current;
    
    bool targetIsArm = true;
    Addr base_offset = 0; 
    std::string elfFilePath;
    
    o3::CPU* cpu;  // CPU 指针，用于获取 cycle count
};

} // namespace gem5
#endif