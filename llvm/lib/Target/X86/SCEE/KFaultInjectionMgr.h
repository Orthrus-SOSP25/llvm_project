#ifndef LLVM_LIB_TARGET_X86_SCEE_KFAULTINJECTIONMGR_H
#define LLVM_LIB_TARGET_X86_SCEE_KFAULTINJECTIONMGR_H

#include "llvm/MC/MCInst.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/MC/MCInstrInfo.h"
#include <optional>
#include "json.hpp"

using namespace llvm;

namespace kfj {

using json = nlohmann::json;

enum class WorkMode : int {
  Disabled = 0,
  Inspect = 1,   // Inspect Instruction sequence
  
  Profile = 2,   // Profile and inject int3
  Injection = 3,
};

NLOHMANN_JSON_SERIALIZE_ENUM(WorkMode, {
  {WorkMode::Disabled, nullptr},
  {WorkMode::Inspect, "inspect"},       // print insts and counts
  {WorkMode::Profile, "profile"},       // inject with int3
  {WorkMode::Injection, "injection"},   // inject with custom faults
})

enum class SelectMode : int {
  None = 0,
  Random = 1,
  All = 2,
};

NLOHMANN_JSON_SERIALIZE_ENUM(SelectMode, {
  {SelectMode::None, nullptr},
  {SelectMode::Random, "random"},
  {SelectMode::All, "all"},
})

// the methods allowed to inject faults
enum class FJType : int {
  None = 0,

  Nop = 1,

  BitFlip = 9,
  StuckAt0 = 10,
  StuckAt1 = 11,
};

NLOHMANN_JSON_SERIALIZE_ENUM(FJType, {
  {FJType::None, nullptr},
  {FJType::Nop, "nop"},
  {FJType::StuckAt0, "stuck_at_0"},
  {FJType::StuckAt1, "stuck_at_1"},
  {FJType::BitFlip, "bitflip"},
})

// NOTE(Yanwen):
// fault type means the allowed types of fault injection, e.g. bitflip, stuckat0, stuckat1
// fault category means the category of faults, either computational or consistency

/*
when doing injections on pcs, we pre know 
the category of faults, either computational or consistency
*/
enum class FaultTypeByUnit: int {
  None = 0,
  Computational = 1,
  Consistency = 2,
};

NLOHMANN_JSON_SERIALIZE_ENUM(FaultTypeByUnit, {
  {FaultTypeByUnit::None, nullptr},
  {FaultTypeByUnit::Computational, "computational"},
  {FaultTypeByUnit::Consistency, "consistency"},
})

// All the Hardware Unit Related Fault Types
enum class FaultTypeByUnitDetail: int {
  None = 0,
  ALU = 1, // Arithmetic and logic instructions
  FPU = 2, // Floating-point related instructions
  SIMD = 3, // SIMD instructions
  CC = 4, // Cache coherence
  TSX = 5, // Transactional Synchronization Extensions
};

NLOHMANN_JSON_SERIALIZE_ENUM(FaultTypeByUnitDetail, {
  {FaultTypeByUnitDetail::None, nullptr},
  {FaultTypeByUnitDetail::ALU, "alu"},
  {FaultTypeByUnitDetail::FPU, "fpu"},
  {FaultTypeByUnitDetail::SIMD, "simd"},
  {FaultTypeByUnitDetail::CC, "cc"},
  {FaultTypeByUnitDetail::TSX, "tsx"},
})
enum class MatchMode : int {
  Normal = 0,
  Regex = 2,
};

NLOHMANN_JSON_SERIALIZE_ENUM(MatchMode, {
  {MatchMode::Normal, nullptr},
  {MatchMode::Normal, "normal"},
  {MatchMode::Regex,  "regex"},
})

struct FaultInfo {
  FaultTypeByUnit fault_type_by_unit = FaultTypeByUnit::None; // used in profile stage
  FaultTypeByUnitDetail fault_type_by_unit_detail = FaultTypeByUnitDetail::None;  // used in injection stage

  FJType fault_type;

  size_t repeat_count;

  std::vector<int> pc;  // specific which pc to inject, empty means all, -N means backward counting

  std::vector<int> options;

  std::vector<std::string> insts_only;  // filter insts
  std::vector<std::string> insts_ignore;
};

struct FJProfile {
  // Function Name
  std::string name;

  MatchMode match_mode;

  std::string target_func_name;

  SelectMode select_mode;

  // Current Injected PC
  std::vector<size_t> fjPC;

  std::vector<FaultInfo> faults;

  // How many Faults
  size_t getFjCount() { return fjPC.size(); }
};

class KFaultInjectionMgr {
public:
  KFaultInjectionMgr();

  bool tryFaultInjection(MachineFunction &MF);

  std::optional<FJProfile *> getFunctionFJInfo(const std::string &fname);

  /*
     * Filter instruction that should not be injected any faults.
     * e.g. call, jmp, etc
     *
     * @param Inst to be judged.
     * @return True if the instruction should not be injected any faults.
   */
  bool filterInstruction(const MachineInstr &MI, const FaultInfo &fi);

  /*
     * Mask based on instruction opcode.
     *
     * @param The instruction should be replaced.
   */
  bool maskOnInstruction(MachineInstr* MI);

  /*
     * Mask based on instruction operand.
     *
     * @param The instruction should be replaced.
   */
  bool maskOnOprend(MachineInstr* MI, const FaultInfo* fj);

  std::string demangleFunctionName(const std::string &fname, int *status);

  bool filterNonHardwareInstruction(const MachineInstr& MI);

  bool SetMCInstrInfo(const MCInstrInfo *MCII);

private:
  // Parse config from disk
  int parseConfig(const std::string &ConfigName);

  void applyInspect(MachineFunction &MF);

  void applyFault(const FaultInfo * fi, FJProfile* profile, MachineFunction &MF);

  void iterThroughInsts(MachineFunction &MF, std::function<void(MachineInstr&)> func);

private:
  // TODO(kuriko)
  WorkMode mode = WorkMode::Disabled;

  // TODO(kuriko)
  std::map<std::string, FJProfile> fjProfileMap;

  const MCInstrInfo *MCII = nullptr;
  FaultTypeByUnitDetail inject_type_by_unit_detail = FaultTypeByUnitDetail::None;
};

}  // namespace kfj

#endif // LLVM_LIB_TARGET_X86_SCEE_KFAULTINJECTIONMGR_H
