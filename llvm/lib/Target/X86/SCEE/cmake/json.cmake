set(JSON_INCLUDE_PATH ${CMAKE_BINARY_DIR}/include)

file(DOWNLOAD 
    https://raw.githubusercontent.com/nlohmann/json/develop/single_include/nlohmann/json.hpp
    ${JSON_INCLUDE_PATH}/json.hpp
    SHOW_PROGRESS
)
