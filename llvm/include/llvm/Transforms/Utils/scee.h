#pragma once

#include "llvm/IR/PassManager.h"

namespace llvm {
  class SCEEPass: public PassInfoMixin<SCEEPass> {
    public:
      PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM);
  };
} // namespace llvm
