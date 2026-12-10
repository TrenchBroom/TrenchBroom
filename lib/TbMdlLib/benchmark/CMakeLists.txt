add_executable(TbMdlLibBenchmark)
EMBED_UTF8_MANIFEST(TbMdlLibBenchmark)

target_sources(TbMdlLibBenchmark PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp
)

target_link_libraries(TbMdlLibBenchmark
  PRIVATE
    CompilerConfig
    TbMdlLib
)
