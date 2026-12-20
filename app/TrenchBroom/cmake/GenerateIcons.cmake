# Generate the icon files for macOS and Windows from the SVG images

set(APP_ICON_SOURCE_FILE "${TB_RESOURCE_DIR}/graphics/images/AppIcon.svg")
set(DOC_ICON_SOURCE_FILE "${TB_RESOURCE_DIR}/graphics/images/DocIcon.svg")

set(ICON_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen-icons")

# Windows only finds the Qt DLLs if they are on the path
set(GENERATE_ICON_COMMAND
    ${CMAKE_COMMAND} -E env --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Svg>"
    "$<TARGET_FILE:GenerateIcon>")

# ICON_TARGET_FILES contains the absolute paths to all generated icon files
set(ICON_TARGET_FILES)

if(APPLE)
    # Assemble an Icon Composer document and compile it into
    # - Assets.car, which contains the layered icon for macOS 26 and later
    # - AppIcon.icns for older versions of macOS
    set(APP_ICON_SETTINGS_FILE "${TB_RESOURCE_DIR}/mac/icons/icon.json")
    set(APP_ICON_DOCUMENT_DIR "${ICON_TARGET_DIR}/AppIcon.icon")
    set(APP_ICON_TARGET_FILES "${ICON_TARGET_DIR}/Assets.car" "${ICON_TARGET_DIR}/AppIcon.icns")

    # actool requires a deployment target
    set(APP_ICON_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT APP_ICON_DEPLOYMENT_TARGET)
        set(APP_ICON_DEPLOYMENT_TARGET "13.0")
    endif()

    add_custom_command(OUTPUT ${APP_ICON_TARGET_FILES}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${APP_ICON_DOCUMENT_DIR}/Assets"
        COMMAND ${CMAKE_COMMAND} -E copy "${APP_ICON_SETTINGS_FILE}" "${APP_ICON_DOCUMENT_DIR}/icon.json"
        COMMAND ${CMAKE_COMMAND} -E copy "${APP_ICON_SOURCE_FILE}" "${APP_ICON_DOCUMENT_DIR}/Assets/AppIcon.svg"
        COMMAND actool "${APP_ICON_DOCUMENT_DIR}"
                --compile "${ICON_TARGET_DIR}"
                --app-icon AppIcon
                --platform macosx
                --target-device mac
                --minimum-deployment-target "${APP_ICON_DEPLOYMENT_TARGET}"
                --output-partial-info-plist "${ICON_TARGET_DIR}/AppIcon.plist"
                --output-format human-readable-text
                --errors --warnings --notices
        DEPENDS "${APP_ICON_SETTINGS_FILE}" "${APP_ICON_SOURCE_FILE}"
        VERBATIM)
    list(APPEND ICON_TARGET_FILES ${APP_ICON_TARGET_FILES})

    set(DOC_ICON_TARGET_FILE "${ICON_TARGET_DIR}/DocIcon.icns")
    set(DOC_ICONSET_DIR "${ICON_TARGET_DIR}/DocIcon.iconset")
    add_custom_command(OUTPUT "${DOC_ICON_TARGET_FILE}"
        COMMAND ${GENERATE_ICON_COMMAND} "${DOC_ICON_SOURCE_FILE}" "${DOC_ICONSET_DIR}"
        COMMAND iconutil --convert icns --output "${DOC_ICON_TARGET_FILE}" "${DOC_ICONSET_DIR}"
        DEPENDS GenerateIcon "${DOC_ICON_SOURCE_FILE}"
        VERBATIM)
    list(APPEND ICON_TARGET_FILES "${DOC_ICON_TARGET_FILE}")
elseif(WIN32)
    foreach(ICON_SOURCE_FILE "${APP_ICON_SOURCE_FILE}" "${DOC_ICON_SOURCE_FILE}")
        get_filename_component(ICON_NAME "${ICON_SOURCE_FILE}" NAME_WE)
        set(ICON_TARGET_FILE "${ICON_TARGET_DIR}/${ICON_NAME}.ico")

        add_custom_command(OUTPUT "${ICON_TARGET_FILE}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${ICON_TARGET_DIR}"
            COMMAND ${GENERATE_ICON_COMMAND} "${ICON_SOURCE_FILE}" "${ICON_TARGET_FILE}"
            DEPENDS GenerateIcon "${ICON_SOURCE_FILE}"
            VERBATIM)
        list(APPEND ICON_TARGET_FILES "${ICON_TARGET_FILE}")
    endforeach()
endif()
