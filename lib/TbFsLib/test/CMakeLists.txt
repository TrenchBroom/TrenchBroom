add_executable(TbFsLibTest)
EMBED_UTF8_MANIFEST(TbFsLibTest)

target_sources(TbFsLibTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_CachedFileTree.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_DiskFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_DiskIO.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_DkPakFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_File.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_FileStamp.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_FileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_FileSystemRecord.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_IdPakFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_ImageFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PathMatcher.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_Reader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_RecordingFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_VirtualFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_WadFileSystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_ZipFileSystem.cpp
)

add_compile_definitions(CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1)

target_link_libraries(TbFsLibTest
  PRIVATE
    CompilerConfig
    PrecompileStdHeaders
    Catch2::Catch2WithMain
    TbBaseTestUtilsLib
    TbFsLib
    TbFsTestUtilsLib
)

# Copy fixtures
set(TEST_FIXTURE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fixture)
set(TEST_FIXTURE_DEST_DIR $<TARGET_FILE_DIR:TbFsLibTest>/fixture)

add_custom_command(TARGET TbFsLibTest POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${TEST_FIXTURE_DEST_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${TEST_FIXTURE_SOURCE_DIR}" "${TEST_FIXTURE_DEST_DIR}/test"
)

include(Catch)
catch_discover_tests(TbFsLibTest)
