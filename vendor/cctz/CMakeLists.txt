add_library(bazi_cctz STATIC
    src/time_zone_if.cc
    src/time_zone_info.cc
    src/time_zone_posix.cc
    src/zone_info_source.cc)
target_compile_features(bazi_cctz PRIVATE cxx_std_17)
# Propagate to the private native consumer, not to the installed C ABI.
target_include_directories(bazi_cctz PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(bazi_cctz PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES)
