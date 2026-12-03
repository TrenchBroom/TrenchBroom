add_executable(SingleInstanceLibTest)
EMBED_UTF8_MANIFEST(SingleInstanceLibTest)
target_sources(SingleInstanceLibTest PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src/tst_SingleInstance.cpp"
)

target_link_libraries(SingleInstanceLibTest
  PRIVATE
    CompilerConfig
    SingleInstanceLib
    Catch2::Catch2WithMain
    Qt6::Network
    Qt6::Test
)

set_target_properties(SingleInstanceLibTest PROPERTIES AUTOMOC TRUE)

include(Catch)
catch_discover_tests(SingleInstanceLibTest)
