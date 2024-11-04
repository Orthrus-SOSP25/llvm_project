#include "llvm/Transforms/Utils/scee.h"


using namespace llvm;

PreservedAnalyses SCEEPass::run(Function &F, FunctionAnalysisManager &AM) {
  errs() << F.getName() << "\n";
  return PreservedAnalyses::all();
}
