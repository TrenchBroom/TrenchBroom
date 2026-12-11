CPMAddPackage(
  URI "gh:freetype/freetype#VER-2-15-0"
  OPTIONS
    # TrenchBroom only rasterizes TrueType fonts, so build a minimal freetype
    # without its optional external dependencies.
    "FT_DISABLE_ZLIB ON"
    "FT_DISABLE_BZIP2 ON"
    "FT_DISABLE_PNG ON"
    "FT_DISABLE_HARFBUZZ ON"
    "FT_DISABLE_BROTLI ON"
    "FT_DISABLE_HVF ON"
)

suppress_dependency_warnings(freetype)
apply_sanitizer_options(freetype)
