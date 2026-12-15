add_executable(TbBaseTestUtilsLibTest)
EMBED_UTF8_MANIFEST(TbBaseTestUtilsLibTest)

target_sources(TbBaseTestUtilsLibTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_Matchers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PreferenceOverride.cpp
)

add_compile_definitions(CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1)

target_link_libraries(TbBaseTestUtilsLibTest
  PRIVATE
    CompilerConfig
    PrecompileStdHeaders
    Catch2::Catch2WithMain
    TbBaseTestUtilsLib
)

include(Catch)
catch_discover_tests(TbBaseTestUtilsLibTest)
