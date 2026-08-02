find_package(PkgConfig)

PKG_CHECK_MODULES(PC_GR_RFNM gnuradio-rfnm)

FIND_PATH(
    GR_RFNM_INCLUDE_DIRS
    NAMES gnuradio/rfnm/api.h
    HINTS $ENV{RFNM_DIR}/include
        ${PC_RFNM_INCLUDEDIR}
    PATHS ${CMAKE_INSTALL_PREFIX}/include
          /usr/local/include
          /usr/include
)

FIND_LIBRARY(
    GR_RFNM_LIBRARIES
    NAMES gnuradio-rfnm
    HINTS $ENV{RFNM_DIR}/lib
        ${PC_RFNM_LIBDIR}
    PATHS ${CMAKE_INSTALL_PREFIX}/lib
          ${CMAKE_INSTALL_PREFIX}/lib64
          /usr/local/lib
          /usr/local/lib64
          /usr/lib
          /usr/lib64
          )

include("${CMAKE_CURRENT_LIST_DIR}/gnuradio-rfnmTarget.cmake")

INCLUDE(FindPackageHandleStandardArgs)
FIND_PACKAGE_HANDLE_STANDARD_ARGS(GR_RFNM DEFAULT_MSG GR_RFNM_LIBRARIES GR_RFNM_INCLUDE_DIRS)
MARK_AS_ADVANCED(GR_RFNM_LIBRARIES GR_RFNM_INCLUDE_DIRS)
