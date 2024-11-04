include(ExternalProject)
# include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/yaml-cpp.cmake)
# include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/libyaml.cmake)
# include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/toml11.cmake)
# include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/toml.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/json.cmake)

# include_directories(${YAMLCPP_INSTALL_DIR}/include)
# include_directories(${YAMLCPP_INSTALL_DIR}/lib64)

# include_directories(${LIBYAML_INSTALL_DIR}/include)
# include_directories(${LIBYAML_INSTALL_DIR}/lib64)
# include_directories(${LIBYAML_INSTALL_DIR}/lib)

# include_directories(${TOML11_INCLUDE_DIR})


add_llvm_target(KFaultInjection
  X86InstrFaultInjectionPass.cpp
  KFaultInjectionMgr.cpp
  InstsClassifyHelper.cpp

  LINK_COMPONENTS
  Analysis
  AsmPrinter
  CodeGen
  Core
  Instrumentation
  MC
  SelectionDAG
  Support
  Target
  TargetParser
  TransformUtils
  X86Desc
  X86Info
  GlobalISel
  ProfileData
  CFGuard
)

include_directories(${JSON_INCLUDE_DIR})
include_directories(${CMAKE_BINARY_DIR}/json)
target_include_directories(LLVMKFaultInjection PUBLIC ${JSON_INCLUDE_DIR})

#target_compile_options(LLVMKFaultInjection PRIVATE "-std=c++2a")
target_compile_features(LLVMKFaultInjection PUBLIC cxx_std_20)
target_compile_options(LLVMKFaultInjection PUBLIC "-Wno-unused-variable")

add_custom_command(
  OUTPUT
        ${CMAKE_BINARY_DIR}/config.json
        FORCE_BUILD
  COMMAND
        ${CMAKE_COMMAND} -E copy
        ${CMAKE_CURRENT_SOURCE_DIR}/config.json
        ${CMAKE_BINARY_DIR}/config.json
)

add_custom_target(COPY_CONFIG
  DEPENDS
        ${CMAKE_BINARY_DIR}/config.json
        FORCE_BUILD
)

add_dependencies(LLVMKFaultInjection COPY_CONFIG)

# target_link_libraries(LLVMKFaultInjection nlohmann_json)

# add_dependencies(LLVMKFaultInjection json)

# target_link_libraries(LLVMKFaultInjection ${YAMLCPP_LIB_DIR}/libyaml-cpp.a)
# target_link_libraries(LLVMKFaultInjection ${LIBYAML_LIB_DIR}/libyaml.a)



