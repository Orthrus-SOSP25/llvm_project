#ifndef LLVM_INSTSCLASSIFYHELPER_H
#define LLVM_INSTSCLASSIFYHELPER_H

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

using namespace llvm;

namespace kfj {
    bool IsMov(const MachineInstr& MI);
    bool IsBranch(const MachineInstr& MI);

    bool IsNotSuggestedFJInst(const MachineInstr& MI);

    // bool IsBasicArithmetic(const MachineInstr& MI);
}

#endif // LLVM_INSTSCLASSIFYHELPER_H
