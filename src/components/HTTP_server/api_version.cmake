# Reads `info.version` of the OpenAPI contract (api/openapi.yaml) so that the firmware announces
# exactly the version of the spec it was built from (api_version of GET /api/system/config/device-info).
# One source: no constant to keep in step by hand. The configure FAILS if the value is not x.y.z,
# so the firmware never announces an empty or malformed version.
#
# The `info:` block runs from the "info:" line to the next line that starts at column 0. Its keys are
# found by their indentation (that of the first key of the block), so the file may indent `info:` any way.
function(ekos_read_api_version SPEC_FILE OUT_VAR)
    if(NOT EXISTS "${SPEC_FILE}")
        message(FATAL_ERROR "EKOS_API_VERSION: the API spec ${SPEC_FILE} does not exist")
    endif()

    file(READ "${SPEC_FILE}" SPEC_TEXT)

    string(REGEX MATCH "(^|\n)info:[^\n]*\n(([ \t][^\n]*)?\n)*" INFO_BLOCK "${SPEC_TEXT}")
    if(INFO_BLOCK STREQUAL "")
        message(FATAL_ERROR "EKOS_API_VERSION: no `info:` block found in ${SPEC_FILE}")
    endif()

    string(REGEX MATCH "\n([ \t]+)[^ \t\n#]" FIRST_KEY "${INFO_BLOCK}")
    set(INDENT "${CMAKE_MATCH_1}")
    if(INDENT STREQUAL "")
        message(FATAL_ERROR "EKOS_API_VERSION: the `info:` block of ${SPEC_FILE} has no keys")
    endif()

    set(VERSION_VALUE "")
    string(REGEX MATCH "\n${INDENT}version:[ \t]*[\"']?([^ \t\n\"'#]*)" VERSION_LINE "${INFO_BLOCK}")
    set(VERSION_VALUE "${CMAKE_MATCH_1}")

    if(NOT VERSION_VALUE MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        message(FATAL_ERROR "EKOS_API_VERSION: `info.version` of ${SPEC_FILE} must be a semver x.y.z, found '${VERSION_VALUE}'")
    endif()

    set(${OUT_VAR} "${VERSION_VALUE}" PARENT_SCOPE)
endfunction()
