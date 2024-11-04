#!/bin/bash

export CC=gcc
export CXX=g++

mkdir -p build
rm -rf build/*
cd build
cmake \
    -G Ninja \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DLLVM_DISABLE_ABI_BREAKING_CHECKS_ENFORCING=on  \
    -DLLVM_ENABLE_PROJECTS="clang;lld" \
    -DCMAKE_INSTALL_PREFIX=~/.local/dev/llvm16 \
    -DCMAKE_BUILD_TYPE=Release \
    -DCLANG_ENABLE_BOOTSTRAP=On \
    -DLLVM_TARGETS_TO_BUILD="X86" \
    ../llvm

ninja 
ninja install
cp compile_commands.json ../
