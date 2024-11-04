ExternalProject_Add(toml11
  SOURCE_DIR  "${CMAKE_BINARY_DIR}/toml11"

  GIT_REPOSITORY "https://github.com/ToruNiina/toml11.git"
  GIT_TAG "dcfe39a"

  CONFIGURE_COMMAND ""
  BUILD_COMMAND ""
  INSTALL_COMMAND ""
)

ExternalProject_Get_Property(toml11 SOURCE_DIR)
set(TOML11_INSTALL_DIR ${SOURCE_DIR})
set(TOML11_INCLUDE_DIR ${TOML11_INSTALL_DIR})

message(TOML11_include_path=${TOML11_INCLUDE_DIR})