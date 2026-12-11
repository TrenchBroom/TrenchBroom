CPMAddPackage(
  URI "gh:fmtlib/fmt#12.2.1"
  OPTIONS
    "FMT_DOC OFF"
    "FMT_TEST OFF"
)

suppress_dependency_warnings(fmt)
apply_sanitizer_options(fmt)
