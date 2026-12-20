# Generate the icon files for Windows from the SVG images

set(APP_ICON_SOURCE_FILE "${TB_RESOURCE_DIR}/graphics/images/AppIcon.svg")
set(DOC_ICON_SOURCE_FILE "${TB_RESOURCE_DIR}/graphics/images/DocIcon.svg")

set(ICON_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen-icons")

# Windows only finds the Qt DLLs if they are on the path
set(GENERATE_ICON_COMMAND
    ${CMAKE_COMMAND} -E env --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Svg>"
    "$<TARGET_FILE:GenerateIcon>")

# ICON_TARGET_FILES contains the absolute paths to all generated icon files
set(ICON_TARGET_FILES)

if(WIN32)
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
