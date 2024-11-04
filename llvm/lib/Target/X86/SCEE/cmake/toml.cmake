set(TOML_INCLUDE_PATH ${CMAKE_BINARY_DIR}/toml)

file(DOWNLOAD 
    https://raw.githubusercontent.com/marzer/tomlplusplus/master/toml.hpp 
    ${TOML_INCLUDE_PATH}/toml.hpp
    SHOW_PROGRESS
)

