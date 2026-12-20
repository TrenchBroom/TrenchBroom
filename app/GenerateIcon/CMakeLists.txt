add_executable(GenerateIcon EXCLUDE_FROM_ALL)
EMBED_UTF8_MANIFEST(GenerateIcon)

target_sources(GenerateIcon PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp
)

target_link_libraries(GenerateIcon
  PRIVATE
    CompilerConfig
    Qt6::Svg
)
