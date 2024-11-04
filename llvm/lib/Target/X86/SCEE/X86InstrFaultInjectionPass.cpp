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
#include "llvm/MC/TargetRegistry.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/Target/TargetMachine.h"
// #include "llvm/Target/TargetIntrin.h"
#include "llvm/MC/MCSymbol.h"

#include <cxxabi.h>

#include "KFaultInjectionMgr.h"

using namespace llvm;
using namespace kfj;

#define PASS_KEY "x86-instr-faultinjection"
#define DEBUG_TYPE PASS_KEY

#define X86_MACHINEINSTR_PRINTER_PASS_NAME "X86 machineinstr fault injection pass"

namespace {

  class X86InstrFaultInjection final : public MachineFunctionPass {
    public:
      static char ID;
      X86InstrFaultInjection() : MachineFunctionPass(ID) {}
      StringRef getPassName() const override { return X86_MACHINEINSTR_PRINTER_PASS_NAME; }
    bool runOnMachineFunction(MachineFunction &MF) override;

    private:
    kfj::KFaultInjectionMgr FjMgr;
    const MCInstrInfo *MCII = nullptr;
  };

} // end of anonymous namespace

char X86InstrFaultInjection::ID = 0;

bool X86InstrFaultInjection::runOnMachineFunction(MachineFunction &MF) {

  kouts() << "\nCurrent Machine Function: " << MF.getName();
  MCII = MF.getSubtarget().getInstrInfo();
  if (auto RealFName = FjMgr.demangleFunctionName(MF.getName().str(), nullptr); 
      RealFName.size() != 0){
    kouts() << "  [Real: " << RealFName << "]";
  } 
  // auto filename = MF.getFunction().getSubprogram()->getFile()->getFilename();
  // kouts() << "@[" << filename << "]\n";
  kouts() << "\n";

  FjMgr.SetMCInstrInfo(MCII);

  // Do Fault Injection on current Function.
  bool Flag = FjMgr.tryFaultInjection(MF);

   int cnt = 0;
   for (MachineBasicBlock& MBB : MF) {
     for (MachineInstr& MI : MBB) {
       if (FjMgr.filterNonHardwareInstruction(MI)) continue;
       kouts() << "[New." << cnt++ << "] " << MI.getOpcode() << "|" << MI;
     }
   }

  return Flag;
}

INITIALIZE_PASS(X86InstrFaultInjection, PASS_KEY,
    X86_MACHINEINSTR_PRINTER_PASS_NAME,
    true, // is CFG only?
    true  // is analysis?
)

FunctionPass *llvm::createX86InstrFaultInjectionPass() {
  return new X86InstrFaultInjection();
}

      // case X86::ADD32mi8:
      // case X86::ADD32i32:
      // case X86::ADD32ri:
      // case X86::ADD32mi:
      // case X86::ADD32rm:

//      case X86::ADDPDrr:
//      case X86::ADDPDrm:
//      case X86::ADDPSrr:
//      case X86::ADDPSrm:
//      case X86::ADD64rr:
//      case X86::ADD64mr:
//      case X86::ADD64ri8:
//      case X86::ADD64i32:
//      case X86::ADD64ri32:
//      case X86::ADD64mi32:
//      case X86::ADD64rm:
//      case X86::ADD16rr:
//      case X86::ADD16mr:
//      case X86::ADD16ri8:
//      case X86::ADD16mi8:
//      case X86::ADD16i16:
//      case X86::ADD16ri:
//      case X86::ADD16mi:
//      case X86::ADD16rm:
//      case X86::ADD8rr:
//      case X86::ADD8mr:
//      case X86::ADD8i8:
//      case X86::ADD8ri:
//      case X86::ADD8mi:
//      case X86::ADD8rm:
// case X86::ADD32mr:
