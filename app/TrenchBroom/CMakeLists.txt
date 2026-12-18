include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateManual.cmake)

set(APP_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(TB_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")

set(APP_SOURCE
    "${APP_SOURCE_DIR}/Main.cpp"
    "${TB_RESOURCE_DIR}/qrc/resources.qrc")

# OS X app bundle configuration, must happen before the executable is added
if(APPLE)
    # Configure icons
    set(MACOSX_ICON_FILES "${TB_RESOURCE_DIR}/mac/icons/AppIcon.icns" "${TB_RESOURCE_DIR}/mac/icons/DocIcon.icns")
    set(APP_SOURCE ${APP_SOURCE} ${MACOSX_ICON_FILES})
    set_source_files_properties(${MACOSX_ICON_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

    # Configure button bitmaps etc.
    file(GLOB_RECURSE MACOSX_IMAGE_FILES CONFIGURE_DEPENDS "${TB_RESOURCE_DIR}/graphics/images/*")
    set(APP_SOURCE ${APP_SOURCE} ${MACOSX_IMAGE_FILES})
    set_source_files_properties(${MACOSX_IMAGE_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/images)

    # Configure fonts
    file(GLOB_RECURSE MACOSX_FONT_FILES CONFIGURE_DEPENDS "${TB_RESOURCE_DIR}/fonts/*.*")
    set(APP_SOURCE ${APP_SOURCE} ${MACOSX_FONT_FILES})
    set_source_files_properties(${MACOSX_FONT_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/fonts)

    # Configure default resources
    # Collect all default resources
    file(GLOB_RECURSE MACOSX_DEFAULT_FILES CONFIGURE_DEPENDS RELATIVE ${TB_RESOURCE_DIR}/defaults "${TB_RESOURCE_DIR}/defaults/*")

    # Set correct locations for default resources
    foreach(DEFAULT_FILE ${MACOSX_DEFAULT_FILES})
        get_filename_component(DEFAULT_FILE_DIR "${DEFAULT_FILE}" DIRECTORY)
        set(DEFAULT_FILE "${TB_RESOURCE_DIR}/defaults/${DEFAULT_FILE}")

        set(APP_SOURCE ${APP_SOURCE} ${DEFAULT_FILE})
        set_source_files_properties(${DEFAULT_FILE} PROPERTIES  MACOSX_PACKAGE_LOCATION Resources/defaults/${DEFAULT_FILE_DIR})
    endforeach()

    # Configure game resources
    # Collect all game resources
    file(GLOB_RECURSE MACOSX_GAME_FILES CONFIGURE_DEPENDS RELATIVE ${TB_RESOURCE_DIR}/games "${TB_RESOURCE_DIR}/games/*")

    # Set correct locations for game files
    foreach(GAME_FILE ${MACOSX_GAME_FILES})
        get_filename_component(GAME_FILE_DIR "${GAME_FILE}" DIRECTORY)
        set(GAME_FILE "${TB_RESOURCE_DIR}/games/${GAME_FILE}")

        set(APP_SOURCE ${APP_SOURCE} ${GAME_FILE})
        set_source_files_properties(${GAME_FILE} PROPERTIES  MACOSX_PACKAGE_LOCATION Resources/games/${GAME_FILE_DIR} HEADER_FILE_ONLY ON)
    endforeach()

    # Collect all untested game resources. These are only bundled in Debug builds.
    file(GLOB_RECURSE MACOSX_GAME_TESTING_FILES CONFIGURE_DEPENDS RELATIVE ${TB_RESOURCE_DIR}/games-testing "${TB_RESOURCE_DIR}/games-testing/*")

    # Set correct locations for untested game files.
    foreach(GAME_FILE ${MACOSX_GAME_TESTING_FILES})
        get_filename_component(GAME_FILE_DIR "${GAME_FILE}" DIRECTORY)
        set(GAME_FILE "${TB_RESOURCE_DIR}/games-testing/${GAME_FILE}")

        list(APPEND MACOSX_GAME_TESTING_SOURCE_FILES "${GAME_FILE}")
        set_source_files_properties(${GAME_FILE} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/games/${GAME_FILE_DIR} HEADER_FILE_ONLY ON)
    endforeach()

    # Configure shaders
    # Collect all shaders
    file(GLOB_RECURSE MACOSX_SHADER_FILES CONFIGURE_DEPENDS
            "${TB_RESOURCE_DIR}/shader/*.fragsh"
            "${TB_RESOURCE_DIR}/shader/*.vertsh")
    set_source_files_properties(${MACOSX_SHADER_FILES} PROPERTIES  MACOSX_PACKAGE_LOCATION Resources/shader)
    set(APP_SOURCE ${APP_SOURCE} ${MACOSX_SHADER_FILES})

    # Configure Qt stylesheets
    file (GLOB_RECURSE MACOSX_STYLESHEET_FILES CONFIGURE_DEPENDS
            "${TB_RESOURCE_DIR}/stylesheets/*.qss")
    set_source_files_properties(${MACOSX_STYLESHEET_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/stylesheets)
    set(APP_SOURCE ${APP_SOURCE} ${MACOSX_STYLESHEET_FILES})

    # Configure update scripts
    set_source_files_properties(${LIB_UPDATE_SCRIPT} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/update)
    set(APP_SOURCE ${APP_SOURCE} ${LIB_UPDATE_SCRIPT})

    # Configure manual files
    set_source_files_properties(${INDEX_OUTPUT_PATH} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/manual)
    set_source_files_properties(${DOC_MANUAL_TARGET_FILES_ABSOLUTE} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/manual)
    set_source_files_properties(${DOC_MANUAL_SHORTCUTS_JS_TARGET_ABSOLUTE} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/manual)
    set_source_files_properties(${DOC_MANUAL_TARGET_IMAGE_FILES_ABSOLUTE} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/manual/images)
endif()

# Set up resource compilation for Windows
if(WIN32)
    # Generate the UTF-8 code page manifest referenced by TrenchBroom.rc.in below.
    CONFIGURE_UTF8_MANIFEST(TrenchBroom TB_UTF8_MANIFEST_PATH)

    # Create the windows resource file
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/TrenchBroom.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/TrenchBroom.rc" @ONLY)

    if(COMPILER_IS_MSVC)
        set(APP_SOURCE ${APP_SOURCE} "${CMAKE_CURRENT_BINARY_DIR}/TrenchBroom.rc")
    elseif(MINGW)
        set(CMAKE_RC_COMPILER_INIT windres)
        enable_language(RC)
        set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> <FLAGS> <DEFINES> -i <SOURCE> -o <OBJECT>")
    endif()
endif()

# Set CPACK_PACKAGE_VERSION which is used by CPack.
# Strip the "v" prefix off GIT_DESCRIBE (e.g. "v2020.1-RC1") to produce a CPACK_PACKAGE_VERSION of "2020.1-RC1"
# Debian wants the first character to be a number
string(REGEX REPLACE "^v(.*)" "\\1" CPACK_PACKAGE_VERSION "${GIT_DESCRIBE}")
get_build_platform(APP_PLATFORM_NAME)

# Create the executable target and link with libraries
add_executable(TrenchBroom WIN32 MACOSX_BUNDLE)
target_sources(TrenchBroom PRIVATE ${APP_SOURCE} ${INDEX_OUTPUT_PATH} ${DOC_MANUAL_TARGET_FILES_ABSOLUTE} ${DOC_MANUAL_SHORTCUTS_JS_TARGET_ABSOLUTE} ${DOC_MANUAL_TARGET_IMAGE_FILES_ABSOLUTE})

if(WIN32 AND COMPILER_IS_MSVC)
    # We embed our own application manifest via TrenchBroom.rc; tell the linker not to
    # generate and embed a second one (which would conflict with the RT_MANIFEST resource).
    target_link_options(TrenchBroom PRIVATE "/MANIFEST:NO")
endif()

if(APPLE)
    target_sources(TrenchBroom PRIVATE "$<$<CONFIG:Debug>:${MACOSX_GAME_TESTING_SOURCE_FILES}>")
endif()

target_link_libraries(TrenchBroom
  PRIVATE
    CompilerConfig
    PrecompileQtHeaders
    PrecompileStdHeaders
    Qt6::Svg
    Qt6::Widgets
    SingleInstanceLib
    TbBaseLib
    TbPreferencesLib
    TbUiLib
)

if(COMPILER_IS_MSVC)
    # Request 8MB stack on Windows. Default is 1MB and we need more for the
    # current AABB builder on large maps.
    set(TB_STACK_SIZE 8388608)
    target_link_options(TrenchBroom PRIVATE "/STACK:${TB_STACK_SIZE}")
endif()

# Xcode "new build system" does't allow custom commands to be depended on by two unrelated targets
# In this case, ${INDEX_OUTPUT_PATH} is depended on by TrenchBroom and GenerateManual
# so we must make TrenchBroom depend on GenerateManual (see #3608)
add_dependencies(TrenchBroom GenerateManual)

set_target_properties(TrenchBroom PROPERTIES AUTORCC TRUE)

if(APPLE)
    # Configure variables that are substituted into the plist
    # Set CFBundleName, which controls the application menu label
    set_target_properties(TrenchBroom PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "TrenchBroom")
    # Set CFBundleShortVersionString to "2.0.0". This is displayed in the Finder and Spotlight.
    set_target_properties(TrenchBroom PROPERTIES MACOSX_BUNDLE_SHORT_VERSION_STRING "${CPACK_PACKAGE_VERSION}")
    # Set CFBundleVersion to the git describe output. Apple docs say it should be "three non-negative, period-separated integers with the first integer being greater than zero"
    set_target_properties(TrenchBroom PROPERTIES MACOSX_BUNDLE_BUNDLE_VERSION "${GIT_DESCRIBE}")

    # Set NSHumanReadableCopyright.
    string(TIMESTAMP TB_MACOSX_BUNDLE_COPYRIGHT "Copyright © %Y Kristian Duske. All rights reserved.")
    set_target_properties(TrenchBroom PROPERTIES MACOSX_BUNDLE_COPYRIGHT "${TB_MACOSX_BUNDLE_COPYRIGHT}")

    # Set the path to the plist template
    set_target_properties(TrenchBroom PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${TB_RESOURCE_DIR}/mac/TrenchBroom-Info.plist")

    # macOS only reloads the bundle's icons when the bundle's modification time changes
    set_target_properties(TrenchBroom PROPERTIES LINK_DEPENDS "${MACOSX_ICON_FILES}")
    add_custom_command(TARGET TrenchBroom POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_BUNDLE_DIR:TrenchBroom>"
        VERBATIM)

    # If requested, run macdeployqt which copies the Qt frameworks into the
    # TrenchBroom.app bundle and modifies the TrenchBroom executable to refer to these
    # private copies of the framework instead of the ones in /usr/local. This is slow so
    # only do it if requested.
    if(TB_RUN_MACDEPLOYQT)
        message(STATUS "macdeployqt requested")

        # Get macdeployqt path (hack)
        get_target_property(TB_QMAKE_PATH Qt6::qmake IMPORTED_LOCATION)
        string(REPLACE "qmake" "macdeployqt" TB_MACDEPLOYQT_PATH "${TB_QMAKE_PATH}")
        message(STATUS "macdeployqt found: ${TB_MACDEPLOYQT_PATH}")

        if(TB_SIGN_MAC_BUNDLE)
            # Have macdeployqt codesign the app bundle. See Build.md for more details on
            # how to set up the signing identity.
            add_custom_command(TARGET TrenchBroom POST_BUILD
                COMMAND "${TB_MACDEPLOYQT_PATH}" "$<TARGET_BUNDLE_DIR:TrenchBroom>"
                        "-codesign=${TB_SIGN_IDENTITY}"
                        "-sign-for-notarization=${TB_SIGN_IDENTITY}"
                        "-hardened-runtime"
                        "-verbose=2"
                COMMAND "codesign"
                        "--verify"
                        "--verbose=3"
                        "--deep"
                        "--strict"
                        "$<TARGET_BUNDLE_DIR:TrenchBroom>"
                VERBATIM)
        else()
            # macdeployqt copies the Qt frameworks into the bundle after the executable
            # was linked, which invalidates the linker's ad-hoc signature (the bundle ends
            # up with no CodeResources seal). Gatekeeper then rejects the app as "damaged".
            # Re-sign the whole bundle ad-hoc so it has a valid seal. The app still isn't
            # notarized, so users must clear quarantine, but it is no longer reported as
            # damaged.
            add_custom_command(TARGET TrenchBroom POST_BUILD
                COMMAND "${TB_MACDEPLOYQT_PATH}" "$<TARGET_BUNDLE_DIR:TrenchBroom>"
                COMMAND "codesign"
                        "--force"
                        "--deep"
                        "--sign" "-"
                        "$<TARGET_BUNDLE_DIR:TrenchBroom>"
                VERBATIM)
        endif()
    endif()
endif()

# Copy some Windows-specific resources
if(WIN32)
    # Copy icons to target dir
    add_custom_command(TARGET TrenchBroom PRE_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy "${TB_RESOURCE_DIR}/win32/icons/AppIcon.ico"    "${CMAKE_CURRENT_BINARY_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy "${TB_RESOURCE_DIR}/win32/icons/DocIcon.ico"    "${CMAKE_CURRENT_BINARY_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy "${TB_RESOURCE_DIR}/win32/icons/WindowIcon.ico" "${CMAKE_CURRENT_BINARY_DIR}")

    # Run windeployqt which copies the Qt dlls into the deployable folder, along with necessary runtime dlls by the compiler
    # Only copy translations on release builds, as deploying them takes significantly longer
    if(NOT TB_SKIP_WINDEPLOYQT)
        message(STATUS "windeployqt requested")

        # Get windeployqt path (hack)
        get_target_property(TB_QMAKE_PATH Qt6::qmake IMPORTED_LOCATION)
        string(REPLACE "qmake" "windeployqt" TB_WINDEPLOYQT_PATH "${TB_QMAKE_PATH}")
        message(STATUS "windeployqt found: ${TB_WINDEPLOYQT_PATH}")

        add_custom_command(TARGET TrenchBroom POST_BUILD
                COMMAND "${TB_WINDEPLOYQT_PATH}"
                        --no-compiler-runtime
                        $<$<CONFIG:Debug>:--no-translations>
                        "$<TARGET_FILE_DIR:TrenchBroom>")
    else()
        message(STATUS "windeployqt skipped")
    endif()
endif()

# Generate a small stripped PDB for release builds so we get stack traces with symbols
if(COMPILER_IS_MSVC)
    set_target_properties(TrenchBroom PROPERTIES LINK_FLAGS_RELEASE "/DEBUG /PDBSTRIPPED:app/TrenchBroom/TrenchBroom-stripped.pdb /PDBALTPATH:TrenchBroom-stripped.pdb")
endif()

if(${CMAKE_SYSTEM_NAME} MATCHES "Linux|FreeBSD")
    # Make executable name conventional lowercase on linux
    string(TOLOWER TrenchBroom APP_TARGET_NAME_LOWER)
    set_target_properties(TrenchBroom PROPERTIES OUTPUT_NAME ${APP_TARGET_NAME_LOWER})
endif()

function(tb_add_post_build_copy_directory target source destination)
    if(NOT target)
        message(FATAL_ERROR "tb_add_post_build_copy_directory: target is required")
    endif()
    if(NOT source)
        message(FATAL_ERROR "tb_add_post_build_copy_directory: source is required")
    endif()
    if(NOT destination)
        message(FATAL_ERROR "tb_add_post_build_copy_directory: destination is required")
    endif()

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${source}" "${destination}")
endfunction()

function(tb_add_post_build_copy_files target destination)
    if(NOT target)
        message(FATAL_ERROR "tb_add_post_build_copy_files: target is required")
    endif()
    if(NOT destination)
        message(FATAL_ERROR "tb_add_post_build_copy_files: destination is required")
    endif()

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${destination}")
    foreach(source IN LISTS ARGN)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy "${source}" "${destination}")
    endforeach()
endfunction()

# Set up the resources and DLLs for the executable
set(APP_RESOURCE_DEST_DIR "$<TARGET_FILE_DIR:TrenchBroom>")

if(WIN32 OR ${CMAKE_SYSTEM_NAME} MATCHES "Linux|FreeBSD")
    # Copy button images to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/graphics/images" "${APP_RESOURCE_DEST_DIR}/images")

    # Copy fonts to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/fonts" "${APP_RESOURCE_DEST_DIR}/fonts")

    # Copy default resources to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/defaults/" "${APP_RESOURCE_DEST_DIR}/defaults")

    # Copy game files to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/games/" "${APP_RESOURCE_DEST_DIR}/games")

    # Copy untested game files to resources directory in Debug builds.
    add_custom_command(TARGET TrenchBroom POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -D TB_CONFIG=$<CONFIG>
            -D REQUIRED_CONFIG=Debug
            -D SRC="${TB_RESOURCE_DIR}/games-testing/"
            -D DST="${APP_RESOURCE_DEST_DIR}/games"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyDirectoryIfConfig.cmake")

    # Copy shader files to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/shader" "${APP_RESOURCE_DEST_DIR}/shader")

    # Copy Qt stylesheet files to resources directory
    tb_add_post_build_copy_directory(TrenchBroom "${TB_RESOURCE_DIR}/stylesheets" "${APP_RESOURCE_DEST_DIR}/stylesheets")

    # Copy update scripts to resources directory
    tb_add_post_build_copy_files(TrenchBroom "${APP_RESOURCE_DEST_DIR}/update" "${LIB_UPDATE_SCRIPT}")

    # Copy manual files to resource directory
    tb_add_post_build_copy_files(
        TrenchBroom
        "${APP_RESOURCE_DEST_DIR}/manual"
        "${INDEX_OUTPUT_PATH}"
        "${DOC_MANUAL_SHORTCUTS_JS_TARGET_ABSOLUTE}"
        ${DOC_MANUAL_TARGET_FILES_ABSOLUTE}
    )
    tb_add_post_build_copy_files(
        TrenchBroom
        "${APP_RESOURCE_DEST_DIR}/manual/images"
        ${DOC_MANUAL_TARGET_IMAGE_FILES_ABSOLUTE}
    )
endif()

# Common CPack configuration
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(APP_PACKAGE_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
    set(APP_PACKAGE_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(APP_PACKAGE_FILE_NAME "TrenchBroom-${APP_PLATFORM_NAME}-${APP_PACKAGE_ARCH}-${GIT_DESCRIBE}-${CMAKE_BUILD_TYPE}")
set(CPACK_PACKAGE_FILE_NAME ${APP_PACKAGE_FILE_NAME})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "TrenchBroom Level Editor")
set(CPACK_PACKAGE_VENDOR "TrenchBroom")
# We want stack trace symbols even in our release builds, so don't strip.
set(CPACK_STRIP_FILES FALSE)

# Platform specific CPack configuration
if(WIN32)
    # Copy PDB files (msvc debug symbols)
    if(COMPILER_IS_MSVC)
        install(FILES
            "$<TARGET_FILE_DIR:TrenchBroom>/TrenchBroom.pdb"
            DESTINATION . COMPONENT TrenchBroom
            CONFIGURATIONS Debug RelWithDebInfo)
        install(FILES
            "$<TARGET_FILE_DIR:TrenchBroom>/TrenchBroom-stripped.pdb"
            DESTINATION . COMPONENT TrenchBroom
            CONFIGURATIONS Release)
    endif()

    install(TARGETS TrenchBroom RUNTIME DESTINATION . COMPONENT TrenchBroom)
    install(CODE [[
        # The regexes are a workaround for https://gitlab.kitware.com/cmake/cmake/-/issues/22431
        file(GET_RUNTIME_DEPENDENCIES
            RESOLVED_DEPENDENCIES_VAR RESOLVED_DLLS
            PRE_EXCLUDE_REGEXES "api-ms-.*" "ext-ms-.*" "hvsifiletrust.dll"
            POST_EXCLUDE_REGEXES ".*[Ss][Yy][Ss][Tt][Ee][Mm]32.*"
            EXECUTABLES "$<TARGET_FILE:TrenchBroom>")

        message("Packaging .DLL's:")
        foreach(DLL ${RESOLVED_DLLS})
            message("${DLL}")
            file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}" FILES "${DLL}")
        endforeach()
    ]])

    # Qt plugins etc.
    install(DIRECTORY
            "$<TARGET_FILE_DIR:TrenchBroom>/platforms"
            "$<TARGET_FILE_DIR:TrenchBroom>/styles"
            "$<TARGET_FILE_DIR:TrenchBroom>/tls"
            DESTINATION . COMPONENT TrenchBroom)

    
    #Manual
    install(FILES ${INDEX_OUTPUT_PATH} DESTINATION manual COMPONENT TrenchBroom)
    install(FILES ${DOC_MANUAL_SHORTCUTS_JS_TARGET_ABSOLUTE} DESTINATION manual COMPONENT TrenchBroom)
    install(FILES
            ${DOC_MANUAL_TARGET_FILES_ABSOLUTE}
            DESTINATION manual COMPONENT TrenchBroom)
    install(FILES
            ${DOC_MANUAL_TARGET_IMAGE_FILES_ABSOLUTE}
            DESTINATION manual/images COMPONENT TrenchBroom)
    install(DIRECTORY
            "${TB_RESOURCE_DIR}/defaults"
            "${TB_RESOURCE_DIR}/fonts"
            "${TB_RESOURCE_DIR}/games"
            "${TB_RESOURCE_DIR}/graphics/images"
            "${TB_RESOURCE_DIR}/shader"
            "${TB_RESOURCE_DIR}/stylesheets"
            DESTINATION . COMPONENT TrenchBroom)
    install(FILES
            ${LIB_UPDATE_SCRIPT}
            DESTINATION update COMPONENT TrenchBroom)
    install(CODE [[
        set(TB_INSTALL_UPDATE_SCRIPT "${CMAKE_INSTALL_PREFIX}/update/install_update.bat")
        file(GLOB_RECURSE TB_INSTALLED_FILES
             LIST_DIRECTORIES FALSE
             RELATIVE "${CMAKE_INSTALL_PREFIX}"
             "${CMAKE_INSTALL_PREFIX}/*")
        list(SORT TB_INSTALLED_FILES)

        file(GLOB_RECURSE TB_INSTALLED_PATHS
             LIST_DIRECTORIES TRUE
             RELATIVE "${CMAKE_INSTALL_PREFIX}"
             "${CMAKE_INSTALL_PREFIX}/*")
        foreach(TB_INSTALLED_PATH ${TB_INSTALLED_PATHS})
            if(IS_DIRECTORY "${CMAKE_INSTALL_PREFIX}/${TB_INSTALLED_PATH}")
                list(APPEND TB_INSTALLED_DIRS "${TB_INSTALLED_PATH}")
            endif()
        endforeach()
        list(SORT TB_INSTALLED_DIRS)
        list(REVERSE TB_INSTALLED_DIRS)

        string(APPEND TB_DELETE_INSTALLED_FILES_COMMANDS "rem TB_DELETE_INSTALLED_FILES_BEGIN\n")
        foreach(TB_INSTALLED_FILE ${TB_INSTALLED_FILES})
            string(REPLACE "/" "\\" TB_INSTALLED_FILE_NATIVE "${TB_INSTALLED_FILE}")
            string(APPEND TB_DELETE_INSTALLED_FILES_COMMANDS "if exist \"%TARGET%\\${TB_INSTALLED_FILE_NATIVE}\" del /f /q \"%TARGET%\\${TB_INSTALLED_FILE_NATIVE}\" && echo %TARGET%\\${TB_INSTALLED_FILE_NATIVE}\n")
        endforeach()
        foreach(TB_INSTALLED_DIR ${TB_INSTALLED_DIRS})
            string(REPLACE "/" "\\" TB_INSTALLED_DIR_NATIVE "${TB_INSTALLED_DIR}")
            string(APPEND TB_DELETE_INSTALLED_FILES_COMMANDS "rd \"%TARGET%\\${TB_INSTALLED_DIR_NATIVE}\" 2>nul\n")
        endforeach()
        string(APPEND TB_DELETE_INSTALLED_FILES_COMMANDS "rem TB_DELETE_INSTALLED_FILES_END")

        file(READ "${TB_INSTALL_UPDATE_SCRIPT}" TB_INSTALL_UPDATE_SCRIPT_CONTENT)
        string(REPLACE
               "rem TB_DELETE_INSTALLED_FILES"
               "${TB_DELETE_INSTALLED_FILES_COMMANDS}"
               TB_INSTALL_UPDATE_SCRIPT_CONTENT
               "${TB_INSTALL_UPDATE_SCRIPT_CONTENT}")
        file(WRITE "${TB_INSTALL_UPDATE_SCRIPT}" "${TB_INSTALL_UPDATE_SCRIPT_CONTENT}")
    ]])
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY FALSE)

    set(CPACK_PACKAGE_FILE_EXT "zip")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateChecksum.bat.in" "${CMAKE_BINARY_DIR}/generate_checksum.bat" @ONLY)
elseif(APPLE)
    install(TARGETS TrenchBroom BUNDLE DESTINATION . COMPONENT TrenchBroom)

    set(CPACK_PACKAGE_FILE_EXT "zip")
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY FALSE)

    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/SignMacOsArchive.sh.in" "${CMAKE_CURRENT_BINARY_DIR}/sign_macos_archive.sh" @ONLY)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateChecksum.sh.in" "${CMAKE_CURRENT_BINARY_DIR}/generate_checksum.sh" @ONLY)
elseif(${CMAKE_SYSTEM_NAME} MATCHES "Linux")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")

    set(LINUX_RESOURCE_LOCATION "share/TrenchBroom")
    set(LINUX_TARGET_RESOURCE_DIRECTORY ${CPACK_PACKAGING_INSTALL_PREFIX}/${LINUX_RESOURCE_LOCATION})

    # add mime type definitions
    install(FILES "${TB_RESOURCE_DIR}/linux/trenchbroom.xml" DESTINATION "share/mime/packages/" COMPONENT TrenchBroom)

    # configure install scripts
    configure_file(${TB_RESOURCE_DIR}/linux/postinst ${CMAKE_CURRENT_BINARY_DIR}/linux/postinst @ONLY)
    configure_file(${TB_RESOURCE_DIR}/linux/prerm ${CMAKE_CURRENT_BINARY_DIR}/linux/prerm @ONLY)
    configure_file(${TB_RESOURCE_DIR}/linux/postrm ${CMAKE_CURRENT_BINARY_DIR}/linux/postrm @ONLY)

    # add files
    install(TARGETS TrenchBroom RUNTIME DESTINATION bin COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fonts"           DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/defaults"        DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/games"           DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/manual"          DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/images"          DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shader"          DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/stylesheets"     DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/update"          DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(FILES "${CMAKE_SOURCE_DIR}/LICENSE.txt"                 DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)
    install(FILES "${TB_RESOURCE_DIR}/linux/copyright"            DESTINATION ${LINUX_RESOURCE_LOCATION} COMPONENT TrenchBroom)

    # configure AppImage via an external CPack generator
    set(CPACK_PACKAGE_FILE_EXT "zip")
    set(TB_LINUXDEPLOY_PATH "${CMAKE_BINARY_DIR}/linuxdeploy-x86_64.AppImage")
    get_target_property(TB_QMAKE_PATH Qt6::qmake IMPORTED_LOCATION)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/AppImageGenerator.cmake.in" "${CMAKE_BINARY_DIR}/AppImageGenerator.cmake" @ONLY)

    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateChecksum.sh.in" "${CMAKE_CURRENT_BINARY_DIR}/generate_checksum.sh" @ONLY)
    set(CPACK_EXTERNAL_PACKAGE_SCRIPT "${CMAKE_BINARY_DIR}/AppImageGenerator.cmake")
    set(CPACK_EXTERNAL_ENABLE_STAGING True)
    set(CPACK_GENERATOR "External")
endif()

# FetchContent_Declare(... EXCLUDE_FROM_ALL) on every dependency in
# cmake/dependencies/ keeps their install() rules from running at all, so no
# dev artifacts (headers, pkgconfig, *_development, Unspecified components)
# reach the install tree. This is a second line of defense: on Linux, having
# more than one component present makes CPack stage each into its own
# <component>/usr/... subdirectory instead of merging them into usr/
# directly, which broke linuxdeploy's executable lookup. Restrict packaging
# to just the component we actually ship, on every platform.
set(CPACK_COMPONENTS_ALL "TrenchBroom")

include(CPack)
