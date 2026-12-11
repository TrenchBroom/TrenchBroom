# This fork builds FreeImage's bundled codecs, so no external image libraries
# are needed. Leave out the camera RAW, OpenEXR and JPEG XR codecs, which the
# fork enables by default, but which aren't needed for loading textures.
CPMAddPackage(
  URI "gh:danoli3/FreeImage#3.19.33"
  OPTIONS
    "BUILD_LIBRAWLITE OFF"
    "BUILD_OPENEXR OFF"
    "BUILD_JXR OFF"
)

suppress_dependency_warnings(FreeImage)
apply_sanitizer_options(FreeImage)
