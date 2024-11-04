#include "X86.h"
#include "X86InstrInfo.h"
#include "X86Subtarget.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineMemOperand.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/MC/MCInst.h"

#include <bits/stdint-intn.h>
#include <bits/stdint-uintn.h>
#include <fstream>
#include <string>
#include <map>
#include <cassert>
#include <tuple>
#include <optional>
#include <random>
#include <algorithm>
#include <tuple>

#include <cxxabi.h>

#include "KFaultInjectionMgr.h"
#include "InstsClassifyHelper.h"
// #include "utils.h"

#include "json.hpp"


using namespace llvm;

// TODO: show machine IR input and output, redirect to files

// KFaultInjectionMgr &KFaultInjectionMgr::getInstance() {
//   static KFaultInjectionMgr Instance;
//   return Instance;
// }

namespace kfj {

using json = nlohmann::json;

enum class RegBitOp: int {
  Bitflip = -1,
  Zero = 0,
  One = 1,
};

struct BitOpOptions {
  RegBitOp op;
  int bits;
  bool is_continuous;
};

// type: -1 bitflip, 0 zeros, 1 ones
// caller free buffer.
static auto rng = std::mt19937(std::random_device {} ());
static std::uniform_int_distribution<int> random_position(1, 65535);

/* judge if the machine instruction is a floating point instruction
 * First, check if the instruction is related to simd/float, by checking registers.
 * register xmm, ymm, zmm, means float or simd.
 * Then, check if the instruction is a floating point instruction, by checking the name of the op.
 * If the first character of the op is v, it is a simd instruction.
 * If the first character of the op is not v, it is a floating point instruction.
 */

// declare all the registers related to floating point and simd

#define REG_8(x)  X86::x##0,  X86::x##1,  X86::x##2,  X86::x##3, \
                  X86::x##4,  X86::x##5,  X86::x##6,  X86::x##7

#define REG_16(x) REG_8(x), \
                  X86::x##8,  X86::x##9,  X86::x##10, X86::x##11, \
                  X86::x##12, X86::x##13, X86::x##14, X86::x##15

#define REG_32(x) REG_16(x), \
                  X86::x##16, X86::x##17, X86::x##18, X86::x##19, \
                  X86::x##20, X86::x##21, X86::x##22, X86::x##23, \
                  X86::x##24, X86::x##25, X86::x##26, X86::x##27, \
                  X86::x##28, X86::x##29, X86::x##30, X86::x##31

static const int simd_register_arrays[] = {
  REG_32(XMM),
  REG_32(YMM),
  REG_32(ZMM),
};

unsigned getSIMDRegNumfromMachineInstrWithVec(const MachineInstr& MI, std::vector<int>& simd_reg_vec) {
  // get the number of simd registers in the instruction
  // get the total num of operands
  unsigned simd_reg_num = 0;
  
  auto num_operands = MI.getNumOperands();
  for (unsigned i = 0; i < num_operands; i++) {
    auto opnd = MI.getOperand(i);
    if (opnd.isReg()) {
      auto reg = opnd.getReg();
      if (reg.isVirtual()) continue;
      if (reg.isPhysical()) {
        // emurate all the XMM, YMM, ZMM registers
        // All 32 registers. 32 * 3 = 96
        for (const auto& reg_ref : simd_register_arrays) {
          if (reg == reg_ref) {
            simd_reg_vec.push_back(i);
            simd_reg_num++;
          }
        }
      }
    }
  }
  return simd_reg_num;
}

unsigned getSIMDRegNumfromMachineInstr(const MachineInstr& MI) {
  // get the number of simd registers in the instruction
  // get the total num of operands
  unsigned simd_reg_num = 0;
  
  auto num_operands = MI.getNumOperands();
  for (unsigned i = 0; i < num_operands; i++) {
    auto opnd = MI.getOperand(i);
    if (opnd.isReg()) {
      auto reg = opnd.getReg();
      if (reg.isVirtual()) continue;
      if (reg.isPhysical()) {
        // emurate all the XMM, YMM, ZMM registers
        // All 32 registers. 32 * 3 = 96
        for (const auto& reg_ref : simd_register_arrays) {
          if (reg == reg_ref) {
            simd_reg_num++;
          }
        }
      }
    }
  }
  return simd_reg_num;
}

bool isCRCInst(const MachineInstr& MI, const MCInstrInfo& MCII) {
  auto op = MI.getOpcode();
  auto op_name = MCII.getName(op);
  return op_name.startswith("CRC");
}

bool isFloatOrSIMDInst(const MachineInstr& MI, const MCInstrInfo& MCII) {
  // check if the instruction is related to simd/float, by checking registers.
  // register xmm, ymm, zmm, means float or simd.
  // we put that: if a instruction has over two xmm operands, it is a simd or float instruction.
  auto simd_reg_vec = std::vector<int>();
  auto simd_reg_num = getSIMDRegNumfromMachineInstrWithVec(MI, simd_reg_vec);
  auto op_name = MCII.getName(MI.getOpcode());
  return simd_reg_num > 0 || isCRCInst(MI, MCII) || op_name.contains("F32") || op_name.contains("F64");
}


// NOTE: when you call this function, you already know that the instruction is a simd or float instruction.
bool isCompInstrOrLoadStoreInst(const MachineInstr& MI) {
  // check if the instruction is a computational instruction or load/store instruction
  // load/store instruction: mov, ldr, str, etc.
  // computational instruction: add, sub, mul, div, etc.
  unsigned simd_reg_num = getSIMDRegNumfromMachineInstr(MI);
  if (simd_reg_num > 1 && simd_reg_num < 5) {
    // > 1 Operands Or < 4 Operands
    return true;
  } else {
    return false;
  }
}


/*
  If the instruction name starts with v, it is a simd instruction.
  Else, it is a floating point instruction.
*/
// TODO 
bool isFloatingPointInst(const MachineInstr& MI, const MCInstrInfo& MCII) {
    auto op = MI.getOpcode();
    auto op_name = MCII.getName(op);
    // If the first character of the op is not v, it is a floating point instruction.
    return !op_name.startswith("V");
}

bool isSIMDInst(const MachineInstr& MI, const MCInstrInfo& MCII) {
    auto op = MI.getOpcode();
    auto op_name = MCII.getName(op);
    // If the first character of the op is v, it is a simd instruction.
    return op_name.startswith("V") || isCRCInst(MI, MCII) || op_name.startswith("XORP");
}

// unused
// bool isSIMDInst(const MachineInstr& MI) {
//   return MI.getOpcode() == X86::ADDPSrr || MI.getOpcode() == X86::MULPSrr;
// }

template<typename T, const size_t N>
T get_from_bits(std::bitset<N> bits, int start) {
  int size = sizeof(T); // in bytes
  int l = start; // in bits
  int r = start + size * 8 - 1;
  assert(r < N);

  T ret = 0;
  for (int i = r; i >= l; i--) {
    ret <<= 1;
    ret |= bits[i];
  }

  return ret;
}

// Size N in bytes
template<const size_t N>
std::bitset<N> getRegBitMask(BitOpOptions options) {
  auto type = options.op;
  auto bits = options.bits;
  auto is_continuous = options.is_continuous;

  std::bitset<N> ret(0);

  switch (type) {
  case RegBitOp::Zero:
    ret = ~ret;
    break;
  case RegBitOp::One:
  case RegBitOp::Bitflip:
    break;
  default:
    assert(false);
  }

  if (is_continuous) {
    auto idx = random_position(rng) % (N - bits + 1);
    for (unsigned long i = idx; i < idx + bits; i++) {
      ret[i] = ret[i] ^ 1;
    }
  } else {
    for (int i = 0; i < bits; ++i) {
      auto idx = random_position(rng) % N;
      ret[idx] = ret[idx] ^ 1;
    }
  }

  return ret;
}


KFaultInjectionMgr::KFaultInjectionMgr() {
  // Load config
  // TODO(kuriko): load config from file via `yaml-cpp`
  kouts() << "Fault InjectionMgr: Loading config...\n";

  auto config_path = std::getenv("FJ_CONFIG");
  if (config_path == nullptr) {
    this->mode = WorkMode::Disabled;
  } else {
    parseConfig(config_path);
  }
}

int KFaultInjectionMgr::parseConfig(const std::string& ConfigName) {
  std::ifstream f(ConfigName);
  json j = json::parse(f);

  // Workmode
  this->mode = j["workmode"].template get<WorkMode>();
  assert(this->mode != WorkMode::Disabled);
  kouts() << "WorkMode: " << (int)mode << "\n";

  // kouts() << "SelectMode: " << this->select_mode << "\n";

  for (const auto& profile : j["profiles"]) {
    auto&& profile_name = profile["name"].template get<std::string>();
    auto&& match_mode = profile["match_mode"].template get<MatchMode>();
    auto&& fname = profile["function"].template get<std::string>();

    auto&& select_mode = profile["select_mode"].template get<SelectMode>();

    // the Detail Fault Type, e.g. FPU, SIMD.
    // std::optional<std::string> inject_type;

    int status = 0;
    auto&& target_fname = demangleFunctionName(fname, &status);
    if (status < 0) {
      // Failed to demangle, treat the fname as target_fname;
      target_fname = fname;
    }

    kouts() << "load profile: " << fname << ", using " << target_fname <<"\n";

    std::vector<FaultInfo> faults;
    faults.reserve(profile["faults"].size());
    // types: computational, 

    for (const auto& fault : profile["faults"]) {
      auto&& fault_type_by_unit = fault["category"].template get<FaultTypeByUnit>();
      auto&& fj_type = fault["types"].template get<FJType>();
      size_t repeat_count = fault["repeat_count"].template get<size_t>();
      auto pc = fault["pc"].template get<std::vector<int>>();
      auto&& insts_only = fault["insts_only"].template get<std::vector<std::string>>();
      auto&&  insts_ignore = fault["insts_ignore"].template get<std::vector<std::string>>();

      std::optional<std::string> inject_type;
      auto&& options = fault["options"].template get<std::vector<int>>();
      FaultTypeByUnitDetail inject_type_by_unit_detail = FaultTypeByUnitDetail::None;
      if (fault.contains("inject_type") && !fault["inject_type"].is_null()) {
          inject_type_by_unit_detail = fault["inject_type"].get<FaultTypeByUnitDetail>();
      }

      if (inject_type_by_unit_detail != FaultTypeByUnitDetail::None) {
          kouts() << "Inject type: " << (int)inject_type_by_unit_detail << "\n";
      } else {
          kouts() << "Inject type not found." << "\n";
      }

      this->inject_type_by_unit_detail = inject_type_by_unit_detail;


      std::sort(pc.begin(), pc.end());

      auto &&fj_profile = FaultInfo {
          .fault_type_by_unit = fault_type_by_unit,
          .fault_type_by_unit_detail = inject_type_by_unit_detail,
          .fault_type = fj_type,
          .repeat_count = repeat_count,
          .pc = pc,
          .options = options,
          .insts_only = insts_only,
          .insts_ignore = insts_ignore,
      };

      faults.emplace_back(fj_profile);
    }

    auto&& info = FJProfile {
        .name = profile_name,
        .match_mode = match_mode,
        .target_func_name = target_fname,
        .select_mode = select_mode,
        .fjPC = std::vector<size_t>(),
        .faults = faults,
    };

    kouts() << "Record a new fj profile: [" << target_fname << "]\n";
    this->fjProfileMap.emplace(target_fname, std::move(info));
  }
  return 0;
}

// return the name of the realFname
std::string KFaultInjectionMgr::demangleFunctionName(const std::string& fname, int* status) {
  int _status = 0;
  if (status == nullptr) {
    status = &_status;
  }

  // The caller is responsible for deleting the returned string.
  const char* RealFName = abi::__cxa_demangle(fname.c_str(), nullptr, nullptr, status);
  if (RealFName == nullptr && *status < 0)  {
    switch (*status) {
      case -1:
        //kouts() << "A memory allocation failiure occurred.\n";
        break;
      case -2:
        //kouts() << "mangled_name is not a valid name under the C++ ABI mangling rules.\n";
        break;
      case -3:
        //kouts() << "One of the arguments is invalid.";
        break;
      default:
        errs() << "Invalid status value for demangle\n";
    }
    return std::string();
  } else {
    std::string ret(RealFName);
    delete RealFName;
    return ret;
  }

}

std::optional<FJProfile *> KFaultInjectionMgr::getFunctionFJInfo(const std::string& fname) {
  bool flag = false;

  int status = 0;
  std::string fnameOrig = demangleFunctionName(fname, &status);
  if (status < 0) {
    // Failed to demangle, since the name is from LLVM, this function should be internal function
    // So we use the mangle name as reference.
    fnameOrig = fname;
  }

  std::optional<FJProfile *> default_profile = {};
  if (auto iter = fjProfileMap.find("*"); iter != fjProfileMap.end()) {
    FJProfile *item = &(iter->second);
    default_profile = std::optional<FJProfile*> { item };
  }

  if (fjProfileMap.find(fnameOrig) == fjProfileMap.end()) {
    kouts() << "Cannot Find a FJ Profile [" << fnameOrig << "], ignoring\n";
    return default_profile;
  }

  auto* fj_info = &fjProfileMap.at(fnameOrig);

  return fj_info;
}

template <typename T>
std::vector<const T*> basicSelector(const std::vector<T>& profiles, SelectMode select_mode) {
  auto ret = std::vector<const T*>();
  size_t N = profiles.size();

  switch (select_mode) {
  case SelectMode::Random: {
    size_t idx = rand() % N;
    auto&& tmp = &profiles.at(idx);
    ret.push_back(tmp);
    break;
  }
  case SelectMode::All: {
    ret.reserve(N);
    for (const auto& profile : profiles) {
      ret.push_back(&profile);
    }
    break;
  }
  case SelectMode::None:
  default:
    break;
  }

  return ret;
}

std::vector<const FaultInfo *> faultSelector(const FJProfile * fj) {
  return basicSelector(fj->faults, fj->select_mode);
}

void KFaultInjectionMgr::iterThroughInsts(MachineFunction &MF, std::function<void(MachineInstr&)> func) {
  for (MachineBasicBlock &MBB : MF) {
    for (MachineInstr &MI : MBB) {
      // do not take cfi instructions into consideration
      if (filterNonHardwareInstruction(MI)) continue;
      func(MI);
    }
  }
}

void KFaultInjectionMgr::applyFault(const FaultInfo * fi, FJProfile* profile, MachineFunction &MF) {
  size_t total_insts_cnt = 0;
  iterThroughInsts(MF, [&total_insts_cnt](auto& MI) { ++total_insts_cnt; });

  std::vector<const MachineInstr*> prepare_fj_insts;
  prepare_fj_insts.reserve(total_insts_cnt);

  std::vector<size_t> final_pc;
  if (fi->pc.size() != 0) { // specific pc mode
    final_pc.reserve(fi->pc.size());

    // build pc_range from fault_info
    for (const auto& _pc: fi->pc) {
      if ((size_t)_pc > total_insts_cnt) {
        errs() << "Invalid pc: " << _pc << " / " << total_insts_cnt << "\n";
        exit(-1);
      }
      auto fin_pc = _pc < 0 ? total_insts_cnt + _pc : _pc;
      final_pc.push_back(fin_pc);
    }
  } else {  // random select from filtered insts
    // Random mode for inspect is meaningless
    if (mode == WorkMode::Profile || mode == WorkMode::Inspect) {
      errs() << "Invalid mode for current workmode: " << (int)mode << "\n";
      exit(-1);
    }
    final_pc.reserve(total_insts_cnt);

    int cnt = 0;
    iterThroughInsts(MF, [&](auto& MI) {
      // NOTE(kuriko): We will not filter the instructions here.
      // if (!filterInstruction(MI, *fi)) {
        final_pc.push_back(cnt);
      // }
      ++cnt;
    });
  }

  kouts() << "Function(" << profile->target_func_name << ") Total insts: " << total_insts_cnt << "\n";

  // random select from insts.
  std::vector<size_t> selected_pc;
  size_t n_elems = fi->repeat_count < final_pc.size() ? fi->repeat_count : final_pc.size();
  std::sample(
      final_pc.begin(),
      final_pc.end(),
      std::back_inserter(selected_pc),
      n_elems,
      std::mt19937{std::random_device{}()}
  );

  kouts() << "Try to do fj on:";
  for (const auto& _pc : selected_pc) {
    kouts() << "pc: " << _pc << "/" << total_insts_cnt << "\n";
  }

  std::vector<MachineInstr*> insts;
  insts.reserve(total_insts_cnt);
  std::string faultinfo;
  std::string opname;

  int cnt = 0;
  kouts() << "All instructions:\n";

  iterThroughInsts(MF, [&](auto& MI) {
      insts.push_back(&MI);
      if (IsNotSuggestedFJInst(MI)) {
        kouts() << "[NoFJInst." << cnt << "]: " << MI;
      } else {
        kouts() << "[Inst." << cnt << "]: " << MI;
      }
      ++cnt;
  });

  if (mode == WorkMode::Inspect || mode == WorkMode::Disabled) {
    return;
  }

  // [(idx, inst), ...]
  std::vector<std::tuple<size_t, MachineInstr*>> selected_insts;
  selected_insts.reserve(selected_pc.size());
  for (auto idx: selected_pc) {
    selected_insts.push_back(std::make_tuple(idx, insts[idx]));
  }

  bool function_flag = false;
  if (mode == WorkMode::Profile && fi->fault_type_by_unit == FaultTypeByUnit::Consistency) {
    iterThroughInsts(MF, [&](auto& MI) {
      auto opname = MCII->getName(MI.getOpcode());
      if (opname.find("XCHG") != std::string::npos) {
        faultinfo = "cc atomic";
        function_flag = true;
      }
      // get the first operand, if the instruction is a call, then the first operand is the function name, if it contains "mutex", then it is a mutex instruction
      if (MI.getNumOperands() > 0) {
        const MachineOperand &op0 = MI.getOperand(0);
        if (op0.isSymbol()) {
          StringRef symbolName = op0.getSymbolName();
          if (symbolName.contains("mutex")) {
            faultinfo = "cc mutex";
            function_flag = true;
            return;
          }
        } else if (op0.isGlobal()) {
          const GlobalValue *GV = op0.getGlobal();
          if (GV && GV->getName().contains("mutex")) {
            faultinfo = "cc mutex";
            function_flag = true;
            return;
          }
        }
      }
    });
  }

  for (const auto& [idx, MI] : selected_insts) {
    bool flag = false;

    if (mode == WorkMode::Profile) {
      switch (fi->fault_type_by_unit) {
        case FaultTypeByUnit::None: {
          kouts() << "Invalid fault type by unit: " << (int)fi->fault_type_by_unit << "\n";
          exit(-1);
        }
        case FaultTypeByUnit::Computational: {
          // diff from simd/float and other instructions
          if (isFloatOrSIMDInst(*MI, *MCII)) {
            if (isSIMDInst(*MI, *MCII)) {
              // mark as simd instruction
              faultinfo = "simd";
              faultinfo += isCompInstrOrLoadStoreInst(*MI) ? " calc" : " access";
              opname = MCII->getName(MI->getOpcode());
            } else {
              // mark as floating point instruction
              faultinfo = "fpu";
              faultinfo += isCompInstrOrLoadStoreInst(*MI) ? " calc" : " access";
              opname = MCII->getName(MI->getOpcode());
            }
          } else {
            // is an ALU computational instruction
            // Mark as ALU instruction
            faultinfo = "alu";
            opname = MCII->getName(MI->getOpcode());
          }
          break;
        }        
      }
      flag = true;
      MachineFunction *MF = MI->getMF();
      MachineBasicBlock &MBB = *MI->getParent();
      const X86InstrInfo *TII = MF->getSubtarget<X86Subtarget>().getInstrInfo();
      const X86RegisterInfo *TRI = &TII->getRegisterInfo();

      const auto &INST = TII->get(X86::INT3);
      BuildMI(MBB, MI, MI->getDebugLoc(), INST);
    } else if (mode == WorkMode::Injection) {
      // we judge if a type is right in the python framework, not here.
      switch (fi->fault_type_by_unit_detail) {
        case FaultTypeByUnitDetail::None: {
          kouts() << "Invalid fault type by unit detail: " << (int)fi->fault_type_by_unit_detail << "\n";
          exit(-1);
        }
        case FaultTypeByUnitDetail::FPU:
        case FaultTypeByUnitDetail::ALU:
        case FaultTypeByUnitDetail::SIMD: {
          // TODO
          switch (fi->fault_type) {
            case FJType::Nop: {
              if (!maskOnInstruction(MI)) break;
              flag = true;
              MI->removeFromParent();
              break;
            }
            case FJType::BitFlip:
            case FJType::StuckAt0:
            case FJType::StuckAt1: {
              if (!maskOnOprend(MI, fi)) break;
              flag = true;
              // NOTE(kuriko): Do not remove the instruction, only append the new instruction after the target one.
              // MI->removeFromParent();
              break;
            }
            case FJType::None:
            default:
              break;
          }

          break;
        }
      }
    }

    if (fi->fault_type_by_unit == FaultTypeByUnit::Consistency) {
      // TODO: consistency case
      if (mode == WorkMode::Profile) {
        // TODO:
        // if there is call mutex instruction in the function, or atomic load, then we can mark it as consistency fault
        // we assume that the xchg and mutex will not appear in the same function
        if (function_flag) {
          flag = true;
        }
      } else if (mode == WorkMode::Injection) {
        // TODO:
        switch (fi->fault_type_by_unit_detail) {
          case FaultTypeByUnitDetail::CC: {
              // mutex case
              if (opname.find("mutex") == std::string::npos) {
                // never inject on mutex itself.
              switch (fi->fault_type) {
                case FJType::Nop: {
                  if (!maskOnInstruction(MI)) break;
                  flag = true;
                  MI->removeFromParent();
                  break;
                }
                case FJType::BitFlip:
                case FJType::StuckAt0:
                case FJType::StuckAt1: {
                  if (!maskOnOprend(MI, fi)) break;
                  flag = true;
                  // NOTE(kuriko): Do not remove the instruction, only append the new instruction after the target one.
                  // MI->removeFromParent();
                  break;
                }
                case FJType::None:
                default:
                  break;
              }
              }
            }
            break;
          case FaultTypeByUnitDetail::TSX: {
            // TODO:

            break;
          }
          case FaultTypeByUnitDetail::None:
          {
            kouts() << "Invalid fault type by unit detail: " << (int)fi->fault_type_by_unit_detail << "\n";
            exit(-1);
          }
          default:
            break;
        }
      }
    }

    if (flag) {
      if (kfj::IsNotSuggestedFJInst(*MI)) {
        kouts() << "[Warn] You are fault injecting on a `should not do fj` inst\n";
      }
      kouts() << "[FaultInject] Inst." << idx << ": " << *MI;
      kouts() << "[FaultInfo]: " << faultinfo << " " << opname << "\n";
      kouts() << "=> " << (int)fi->fault_type << "\n";
    }
  }
  // Select `repeat_count` instructions to do fj.

  return;
}

void KFaultInjectionMgr::applyInspect(MachineFunction &MF) {
  size_t cnt = 0;
  // If the instruction is a simd instruction, we allow inject it even it is a mov instruction.
  const auto& MCII_TEMP = *MCII;
  iterThroughInsts(MF, [&cnt, &MCII_TEMP, this](auto &MI) {
    if (isSIMDInst(MI, MCII_TEMP) || inject_type_by_unit_detail == FaultTypeByUnitDetail::CC) {
      kouts() << "[Inst." << cnt << "]: " << MI;
    } else {
      if (IsNotSuggestedFJInst(MI)) {
        kouts() << "[NoFJInst." << cnt << "]: " << MI;
      } else {
        kouts() << "[Inst." << cnt << "]: " << MI;
      }
    }
    cnt++;
  });
}

bool KFaultInjectionMgr::tryFaultInjection(MachineFunction &MF) {
  if (mode == WorkMode::Disabled) return false;

  const std::string& fname = MF.getName().str();

  // get profile->faults
  const auto& ret = getFunctionFJInfo(fname);

  // if we are inspecting, then apply a fake profile
  switch (mode) {
    case WorkMode::Inspect: {
      applyInspect(MF);
      return false;
      break;
    }
    case WorkMode::Profile:
    case WorkMode::Injection: {
      if (!ret.has_value()) { return false; }
      FJProfile * profile = ret.value();

      kouts() << "Applying Profile1: " << profile->name << "\n";

      // base on profile
      const std::vector<const FaultInfo *>& faults = faultSelector(profile);

      for (const auto& fault_info : faults) {
        applyFault(fault_info, profile, MF);
      }
      return true;
      break;
    }
    case WorkMode::Disabled:
    default:
      return false;
      break;
  }

  return false;
}

bool KFaultInjectionMgr::filterNonHardwareInstruction(const MachineInstr& MI) {
  if (MI.isCFIInstruction()) return true;
  if (MI.isDebugInstr()) return true;
  if (MI.isLabel()) return true;
  // kouts() << "[Warn] Treat this as non hardware instr: " << MI;
  return false;
}

bool KFaultInjectionMgr::SetMCInstrInfo(const MCInstrInfo *MCII) {
  if (MCII == nullptr) return false;
  this->MCII = MCII;
  return true;
}

bool KFaultInjectionMgr::filterInstruction(const MachineInstr &MI, const FaultInfo& fi) {
  bool IsCall = MI.isCall();
  bool IsReturn = MI.isReturn();
  bool IsBranch = MI.isBranch();

  // IsMov
  bool IsControlFlow = IsCall || IsReturn || IsBranch;

  if (IsControlFlow) {
    kouts() << "filter(call/branch/ret): " << MI;
    return true;
  }

  bool IsCFI = MI.isCFIInstruction();
  if (IsCFI) {
    kouts() << "filter(cfi): " << MI;
    return true;
  }

  // filter specific instructions from config
  switch (MI.getOpcode()) {
    case X86::JCC_1:
    case X86::JCC_2:
    case X86::JCC_4:
    case X86::JMP_1:
    case X86::JMP_2:
    case X86::JMP_4:
      return true;
    default:
        break;
  }

  return false;
}

// bool maskFPUInsts(MachineInstr *MI, MachineBasicBlock& MBB, const X86InstrInfo * TII, int bits) {
//   bool flag = false;

//   // Make sure that add instruction after the FJ instruction.
//   auto mi_iter = ++MI->getIterator();

//   switch (MI->getOpcode()) {
//   case X86::ADD_FST0r:
//   case X86::SUB_FST0r:
//   case X86::MUL_FST0r:
//   case X86::DIV_FST0r: {
//     flag = true;

//     auto mask = getRegBitMask<64>(1, RegBitOp::Bitflip);
//     // push rax;
//     // mov rax, st0;
//     // xor rax;
//     // mov rax, st0;
//     // pop rax;
//     BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r))
//         .addReg(X86::RAX);

//     BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RAX);
//     break;
//   }
//   default:
//         return false;
//   }

//   return flag;
// }

bool KFaultInjectionMgr::maskOnInstruction(MachineInstr *MI) {
  // retrive the basic info
  MachineFunction *MF = MI->getMF();
  MachineBasicBlock &MBB = *MI->getParent();
  const X86InstrInfo *TII = MF->getSubtarget<X86Subtarget>().getInstrInfo();
  const X86RegisterInfo *TRI = &TII->getRegisterInfo();

  bool Flag = false;

  switch (mode) {
    // case WorkMode::Profile: {
    //   const auto &INST = TII->get(X86::INT3);
    //   BuildMI(MBB, MI, MI->getDebugLoc(), INST);
    //   break;
    // }
    case WorkMode::Injection: {
      // if (maskFPUInsts(MI, MBB, TII)) return true;

      switch (MI->getOpcode()) {
        case X86::JCC_1: {  // FJ on JE like instructions
          // 0/1 2/3 .. 14/15
          auto mbb = MI->getOperand(0).getMBB();
          auto mode = MI->getOperand(1).getImm();

          const auto &INST = TII->get(X86::JCC_1);
          BuildMI(MBB, MI, MI->getDebugLoc(), INST)
            .addMBB(mbb)
            .addImm(mode ^ 1); // je <=> jne like
          break;
        }
        default: {  // Default using nop
          const auto &INST = TII->get(X86::NOOP);
          BuildMI(MBB, MI, MI->getDebugLoc(), INST);
        }
      }
      break;
    }
    // case WorkMode::Inspect:
    // case WorkMode::Disabled:
    default:
      return false;
  }

  Flag = true;
  return Flag;
}


template <const size_t N>
void bitOpOnAVX(
    MachineBasicBlock& MBB,
    MachineInstr* MI,
    const X86InstrInfo* TII,
    Register reg,
    BitOpOptions options
) {
    RegBitOp type = options.op;
    int bits = options.bits;
    bool is_continuous = options.is_continuous;

    std::map<RegBitOp, std::map<size_t, unsigned int>> mm = {
        {RegBitOp::Zero, {
            { 128, X86::VPANDrr, },
            { 256, X86::VPANDYrr, },
        }},
        {RegBitOp::One, {
            { 128, X86::VPANDNrr, },
            { 256, X86::VPANDNYrr, },
        }},
        {RegBitOp::Bitflip, {
            { 128, X86::VPXORQZ128rm, },
            { 256, X86::VPXORQZ256rm, },
        }},
    };

    const auto& inst = TII->get(mm[type][N]);

    auto mask = getRegBitMask<N>(options);

    auto mi_iter = ++MI->getIterator();

    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r))
        .addReg(X86::RAX);

    for (unsigned long i = 0; i < N / 64; i++) {
        uint64_t tmp = get_from_bits<uint64_t>(mask, i * 64);

        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64ri), X86::RAX)
            .addImm(tmp);

        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r), X86::RAX);
    }

    BuildMI(MBB, mi_iter, MI->getDebugLoc(), inst, reg)
        .addReg(reg)
        .addReg(X86::RSP)  
        .addImm(1)         
        .addReg(0)         
        .addImm(0)         
        .addReg(0);       

    for (unsigned long i = 0; i < N / 64 + 1; i++) {
        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RAX);
    }
}


template<typename T>
void bitOpOnReg(
    MachineBasicBlock& MBB,
    MachineInstr* MI,
    const X86InstrInfo * TII,
    Register reg,
    BitOpOptions options
) {
  RegBitOp type = options.op;
  int bits = options.bits;
  bool is_continuous = options.is_continuous;

  auto mi_iter = ++MI->getIterator();
  if (reg != X86::RAX) {
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r), X86::RAX);
  } else {
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r), X86::RBX);
  }

  size_t size = sizeof(T);

  std::map<RegBitOp, std::map<size_t, unsigned int>> mm = {
      {RegBitOp::Zero, {
                           { 1, X86::AND8ri, },
                           { 2, X86::AND16ri, },
                           { 4, X86::AND32ri, },
                           { 8, X86::AND64ri32, },
                       }},
      {RegBitOp::One, {
                           { 1, X86::OR8ri, },
                           { 2, X86::OR16ri, },
                           { 4, X86::OR32ri, },
                           { 8, X86::OR64ri32, },
                       }},
      {RegBitOp::Bitflip, {
                           { 1, X86::XOR8rr, },
                           { 2, X86::XOR16rr, },
                           { 4, X86::XOR32rr, },
                           { 8, X86::XOR64rr, },
                       }},
  };
  const auto opcode = mm[type][size];
  // T mask = getRegBitMask<sizeof(T) * 8>(options).to_ullong();
  size_t num_bits = sizeof(T) * 8;
  uint64_t mask = 0;
  std::random_device rd;
  std::mt19937 gen(rd());
  // std::uniform_int_distribution<> dis(0, 1);
  std::uniform_int_distribution<> dis2(0, num_bits - 1 - bits);
  size_t start = dis2(gen);
  int finish_bit = 0;
  while (1) {
    if (finish_bit >= bits) {
      break;
    }
    mask |= (1ULL << (start + finish_bit));
    finish_bit++;
  }
  // kouts() << "mask: " << mask << " bits: " << bits << " start: " << start << "\n";

  if (reg == X86::RAX) {
      // MOV TO rbx
      if (type == RegBitOp::Bitflip) {
        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64ri), X86::RBX)
        .addImm(mask);
        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(opcode), reg)
        .addReg(reg)
        .addReg(X86::RBX);
      } else {
        BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(opcode), reg)
        .addReg(reg)
        .addImm(mask);
      }
      // MOV reg, rbx
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RBX);
      return;
  }

  if (type == RegBitOp::Bitflip) {
    // mov mask -> RAX
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64ri), X86::RAX)
        .addImm(mask);
    // xor reg, RAX
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(opcode), reg)
        .addReg(reg)
        .addReg(X86::RAX);
  } else {
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(opcode), reg)
        .addReg(reg)
        .addImm(mask);
  }

  BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RAX);
}


unsigned int convertRegToSubReg(unsigned int Reg) {
  
    switch (Reg) {
  case X86::YMM0:
    return X86::XMM0;
  case X86::YMM1:
    return X86::XMM1;
  case X86::YMM2:
    return X86::XMM2;
  case X86::YMM3:
    return X86::XMM3;
  case X86::YMM4:
    return X86::XMM4;
  case X86::YMM5:
    return X86::XMM5;
  case X86::YMM6:
    return X86::XMM6;
  case X86::YMM7:
    return X86::XMM7;
  case X86::YMM8:
    return X86::XMM8;
  case X86::YMM9:
    return X86::XMM9;
  case X86::YMM10:
    return X86::XMM10;
  case X86::YMM11:
    return X86::XMM11;
  case X86::YMM12:
    return X86::XMM12;
  case X86::YMM13:
    return X86::XMM13;
  case X86::YMM14:
    return X86::XMM14;
  case X86::YMM15:
    return X86::XMM15;
  case X86::YMM16:
    return X86::XMM16;
  case X86::YMM17:
    return X86::XMM17;
  case X86::YMM18:
    return X86::XMM18;
  case X86::YMM19:
    return X86::XMM19;
  case X86::YMM20:
    return X86::XMM20;
  case X86::YMM21:
    return X86::XMM21;
  case X86::YMM22:
    return X86::XMM22;
  case X86::YMM23:
    return X86::XMM23;
  case X86::YMM24:
    return X86::XMM24;
  case X86::YMM25:
    return X86::XMM25;
  case X86::YMM26:
    return X86::XMM26;
  case X86::YMM27:
    return X86::XMM27;
  case X86::YMM28:
    return X86::XMM28;
  case X86::YMM29:
    return X86::XMM29;
  case X86::YMM30:
    return X86::XMM30;
  case X86::YMM31:
    return X86::XMM31;
    // ZMM
  case X86::ZMM0:
    return X86::XMM0;
  case X86::ZMM1:
    return X86::XMM1;
  case X86::ZMM2:
    return X86::XMM2;
  case X86::ZMM3:
    return X86::XMM3;
  case X86::ZMM4:
    return X86::XMM4;
  case X86::ZMM5:
    return X86::XMM5;
  case X86::ZMM6:
    return X86::XMM6;
  case X86::ZMM7:
    return X86::XMM7;
  case X86::ZMM8:
    return X86::XMM8;
  case X86::ZMM9:
    return X86::XMM9;
  case X86::ZMM10:
    return X86::XMM10;
  case X86::ZMM11:
    return X86::XMM11;
  case X86::ZMM12:
    return X86::XMM12;
  case X86::ZMM13:
    return X86::XMM13;
  case X86::ZMM14:
    return X86::XMM14;
  case X86::ZMM15:
    return X86::XMM15;
  case X86::ZMM16:
    return X86::XMM16;
  case X86::ZMM17:
    return X86::XMM17;
  case X86::ZMM18:
    return X86::XMM18;
  case X86::ZMM19:
    return X86::XMM19;
  case X86::ZMM20:
    return X86::XMM20;
  case X86::ZMM21:
    return X86::XMM21;
  case X86::ZMM22:
    return X86::XMM22;
  case X86::ZMM23:
    return X86::XMM23;
  case X86::ZMM24:
    return X86::XMM24;
  case X86::ZMM25:
    return X86::XMM25;
  case X86::ZMM26:
    return X86::XMM26;
  case X86::ZMM27:
    return X86::XMM27;
  case X86::ZMM28:
    return X86::XMM28;
  case X86::ZMM29:
    return X86::XMM29;
  case X86::ZMM30:
    return X86::XMM30;
  case X86::ZMM31:
    return X86::XMM31;
  }
  return X86::NoRegister;
}

bool KFaultInjectionMgr::maskOnOprend(MachineInstr *MI, const FaultInfo* fj) {
  auto fj_type = fj->fault_type;
  // retrive the basic info
  MachineFunction *MF = MI->getMF();
  MachineBasicBlock &MBB = *MI->getParent();
  const X86InstrInfo *TII = MF->getSubtarget<X86Subtarget>().getInstrInfo();
  const X86RegisterInfo *TRI = &TII->getRegisterInfo();

  auto reg_bit_op = (RegBitOp)((int)fj_type - (int)FJType::StuckAt0);

  auto mi_iter = MI->getIterator();
  mi_iter++;

  bool Flag = false;

  if (MI->getNumOperands() <= 0) {
    kouts() << "filter(no opnd): " << MI;
    return false;
  }

  auto Opnd0 = MI->getOperand(0);
  if (!Opnd0.isReg()) {
    kouts() << "filter(opnd not reg): " << MI;
    return false;
  }

  auto Opnd0Reg = Opnd0.getReg();
  if (!Opnd0Reg.isPhysical()) {
    return false;
  }

  kouts() << (int)Opnd0Reg << "\n";

  auto options = BitOpOptions {
    .op = reg_bit_op,
    .bits = fj->options.size() < 1 ? 1 : fj->options[0],
    .is_continuous = fj->options.size() < 2 ? true: (bool)fj->options[1],
  };

  // kouts() << "bits " << options.bits << "\n";

  switch (Opnd0Reg) {
    // 8bits
  case X86::AH:
  case X86::AL:
  case X86::BH:
  case X86::BL:
  case X86::CH:
  case X86::CL:
  case X86::DH:
  case X86::DL: {
    Flag = true;
    bitOpOnReg<uint8_t>(MBB, MI, TII, Opnd0Reg, options);
    break;
  }
    // 16bits
  case X86::AX:
  case X86::BX:
  case X86::CX:
  case X86::DX:
  // STACK
  case X86::BP:
  case X86::SP:
  // INDEX
  case X86::DI:
  case X86::SI:
  // IP
  case X86::IP: {
    Flag = true;
    bitOpOnReg<uint16_t>(MBB, MI, TII, Opnd0Reg, options);
    break;
  }
    // Segment
  case X86::CS:
  case X86::DS:
  case X86::ES:
  case X86::FS:
  case X86::GS:
  case X86::SS:
    // 32bits
  case X86::EAX:
  case X86::EBX:
  case X86::ECX:
  case X86::EDX:
    // stack
  case X86::EBP:
  case X86::ESP:
    // index
  case X86::EDI:
  case X86::ESI:

  case X86::EIP: {
    Flag = true;
    bitOpOnReg<uint32_t>(MBB, MI, TII, Opnd0Reg, options);
    break;
  }

    // 64bits
  case X86::RAX:
  case X86::RBX:
  case X86::RCX:
  case X86::RDX:
  case X86::R8:
  case X86::R9:
  case X86::R10:
  case X86::R11:
  case X86::R12:
  case X86::R13:
  case X86::R14:
  case X86::R15:

  case X86::RDI:
  case X86::RSI:

  case X86::RIP: {
    Flag = true;
    bitOpOnReg<uint64_t>(MBB, MI, TII, Opnd0Reg, options);
    break;
  }

  case X86::RBP:
  case X86::RSP: {
    // X64 Stack Frame.
    Flag = true;
    bitOpOnReg<uint64_t>(MBB, MI, TII, Opnd0Reg, options);
    break;
  }
    // XMM
  case X86::XMM0:
  case X86::XMM1:
  case X86::XMM2:
  case X86::XMM3:
  case X86::XMM4:
  case X86::XMM5:
  case X86::XMM6:
  case X86::XMM7:
  case X86::XMM8:
  case X86::XMM9:
  case X86::XMM10:
  case X86::XMM11:
  case X86::XMM12:
  case X86::XMM13:
  case X86::XMM14:
  case X86::XMM15:
  case X86::XMM16:
  case X86::XMM17:
  case X86::XMM18:
  case X86::XMM19:
  case X86::XMM20:
  case X86::XMM21:
  case X86::XMM22:
  case X86::XMM23:
  case X86::XMM24:
  case X86::XMM25:
  case X86::XMM26:
  case X86::XMM27:
  case X86::XMM28:
  case X86::XMM29:
  case X86::XMM30:
  case X86::XMM31: {
    Flag = true;
    {
      bitOpOnAVX<128>(MBB, MI, TII, Opnd0Reg, options);
    }
    break;
  }
    // YMM
  case X86::YMM0:
  case X86::YMM1:
  case X86::YMM2:
  case X86::YMM3:
  case X86::YMM4:
  case X86::YMM5:
  case X86::YMM6:
  case X86::YMM7:
  case X86::YMM8:
  case X86::YMM9:
  case X86::YMM10:
  case X86::YMM11:
  case X86::YMM12:
  case X86::YMM13:
  case X86::YMM14:
  case X86::YMM15:
  case X86::YMM16:
  case X86::YMM17:
  case X86::YMM18:
  case X86::YMM19:
  case X86::YMM20:
  case X86::YMM21:
  case X86::YMM22:
  case X86::YMM23:
  case X86::YMM24:
  case X86::YMM25:
  case X86::YMM26:
  case X86::YMM27:
  case X86::YMM28:
  case X86::YMM29:
  case X86::YMM30:
  case X86::YMM31: {
    Flag = true;
    {
      bitOpOnAVX<256>(MBB, MI, TII, Opnd0Reg, options);
    }
    break;
  }
    // ZMM
  case X86::ZMM0:
  case X86::ZMM1:
  case X86::ZMM2:
  case X86::ZMM3:
  case X86::ZMM4:
  case X86::ZMM5:
  case X86::ZMM6:
  case X86::ZMM7:
  case X86::ZMM8:
  case X86::ZMM9:
  case X86::ZMM10:
  case X86::ZMM11:
  case X86::ZMM12:
  case X86::ZMM13:
  case X86::ZMM14:
  case X86::ZMM15:
  case X86::ZMM16:
  case X86::ZMM17:
  case X86::ZMM18:
  case X86::ZMM19:
  case X86::ZMM20:
  case X86::ZMM21:
  case X86::ZMM22:
  case X86::ZMM23:
  case X86::ZMM24:
  case X86::ZMM25:
  case X86::ZMM26:
  case X86::ZMM27:
  case X86::ZMM28:
  case X86::ZMM29:
  case X86::ZMM30:
  case X86::ZMM31: {
    Flag = true;
    {
      bitOpOnAVX<512>(MBB, MI, TII, Opnd0Reg, options);
    }
    break;
  }
  case X86::ST0:
  case X86::ST1:
  case X86::ST2:
  case X86::ST3:
  case X86::ST4:
  case X86::ST5:
  case X86::ST6:
  case X86::ST7: {
    const size_t base_offset = 28;
    // const size_t stn_offset = 10 * ((int)Opnd0Reg - (int)X86::ST0) + base_offset;
    const size_t stn_offset = 10 * ((int)X86::ST0 - (int)X86::ST0) + base_offset;

    Flag = true;
    auto mask = getRegBitMask<64>(options);

    // push rax  use 64bits
    // push rbx  use 16bits;
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r), X86::RAX);
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::PUSH64r), X86::RBX);

    // sub rsp, 108;
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::SUB64ri8), X86::RSP)
      .addReg(X86::RSP)
      .addImm(108);

    // fsave ($rsp) // 108 bytes
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::FSAVEm))
        .addReg(X86::RSP)
        .addImm(1)  // Scale factor for memory operand
        .addReg(0)  // Index register for memory operand (none)
        .addImm(0)  // Displacement for memory operand
        .addReg(0); // Segment register (typically none for x86-64)

    // mov rax, qword [rsp + offset]
    // mov rbx, imm64
    // xor rax, rbx
    // mov qword [rsp + offset], rax
    auto imm64 = get_from_bits<uint64_t>(mask, 0);
    if (imm64 != 0) {
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64rm), X86::RAX)
          .addReg(X86::RSP)
          .addImm(1)          // Scale factor for memory operand
          .addReg(0)          // Index register for memory operand (none)
          .addImm(stn_offset) // Displacement for memory operand
          .addReg(0);         // Segment register (typically none for x86-64)
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64ri), X86::RBX)
          .addImm(imm64);
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::XOR64rr), X86::RAX)
          .addReg(X86::RAX)
          .addReg(X86::RBX);
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV64mr))
          .addReg(X86::RSP)
          .addImm(1)          // Scale factor for memory operand
          .addReg(0)          // Index register for memory operand (none)
          .addImm(stn_offset) // Displacement for memory operand
          .addReg(0)          // Segment register (typically none for x86-64)
          .addReg(X86::RAX);
    }

    // mov ax, word [rsp + offset + 8]
    // xor ax, mask[64..80]
    // mov word [rsp + offset + 8], ax
    auto imm16 = get_from_bits<uint16_t>(mask, 64);
    if (imm16 != 0) { // FIXME(kuriko): only suitable for xor operation
      size_t std_offset_2 = stn_offset + 8;
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV16rm), X86::AX)
          .addReg(X86::RSP)
          .addImm(1)            // Scale factor for memory operand
          .addReg(0)            // Index register for memory operand (none)
          .addImm(std_offset_2) // Displacement for memory operand
          .addReg(0);           // Segment register (typically none for x86-64)
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::XOR16ri), X86::AX)
          .addImm(imm16);
      BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::MOV16mr))
          .addReg(X86::RSP)
          .addImm(1)            // Scale factor for memory operand
          .addReg(0)            // Index register for memory operand (none)
          .addImm(std_offset_2) // Displacement for memory operand
          .addReg(0)            // Segment register (typically none for x86-64)
          .addReg(X86::AX);
    }
    // frstor ($rsp) // 108 bytes
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::FRSTORm))
        .addReg(X86::RSP)
        .addImm(1)  // Scale factor for memory operand
        .addReg(0)  // Index register for memory operand (none)
        .addImm(0)  // Displacement for memory operand
        .addReg(0); // Segment register (typically none for x86-64)


    // add rsp, 108;
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::ADD64ri8), X86::RSP)
      .addReg(X86::RSP)
      .addImm(108);

    // pop rbx
    // pop rax
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RBX);
    BuildMI(MBB, mi_iter, MI->getDebugLoc(), TII->get(X86::POP64r), X86::RAX);
    break;
  }
  default:
    kouts() << "Found Operand0: " << Opnd0 << "\n";
    break;
  }

  if (isCRCInst(*MI, *MCII)) {
    auto Opnd1Reg = MI->getOperand(0).getReg();
    // kouts() << "filter(crc instr): " << *MI;
    bitOpOnReg<uint64_t>(MBB, MI, TII, Opnd1Reg, options);
  }

  return Flag;
}

} // namespace kfj
