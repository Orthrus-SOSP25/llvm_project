ExternalProject_Add(libyaml
  PREFIX "${CMAKE_BINARY_DIR}/libyaml"
  GIT_REPOSITORY "https://github.com/yaml/libyaml.git"
  GIT_TAG "2c891fc"

  BUILD_IN_SOURCE TRUE
  CONFIGURE_COMMAND ./bootstrap && ./configure --prefix <INSTALL_DIR>
  BUILD_COMMAND make -j
  INSTALL_COMMAND make install
)

ExternalProject_Get_Property(libyaml INSTALL_DIR)
set(LIBYAML_INSTALL_DIR ${INSTALL_DIR})
set(LIBYAML_INCLUDE_DIR ${LIBYAML_INSTALL_DIR}/include)
set(LIBYAML_LIB_DIR ${LIBYAML_INSTALL_DIR}/lib)