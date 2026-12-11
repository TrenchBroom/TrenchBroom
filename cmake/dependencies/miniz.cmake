# miniz's BUILD_EXAMPLES/BUILD_TESTS options already default to off when miniz
# is built as a subproject, so no configuration is needed.
#
# miniz declares cmake_minimum_required(VERSION 3.5), which triggers a
# deprecation warning under CMake 4. Treat it as requesting >= 3.10 to silence it.
set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
CPMAddPackage(
  URI "gh:richgel999/miniz#3.1.2"
  PATCHES "patches/miniz-strip-msvc-flags.patch"
)
unset(CMAKE_POLICY_VERSION_MINIMUM)

suppress_dependency_warnings(miniz)
apply_sanitizer_options(miniz)
