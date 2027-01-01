# Keep generated resources in the build tree. Use files, not shell redirects, for binary-safe output.
if(QA)
    list(APPEND defines /DMYDOT_QA)
endif()
if(CUDA)
    list(APPEND defines /DMYDOT_CUDA)
endif()
execute_process(COMMAND "${COMPILER}" /nologo /TC /EP ${defines} "/I${SDK}/Headers" "/I${SDK}/Resources"
                "${INPUT}" OUTPUT_FILE "${OUTPUT}.rr" COMMAND_ERROR_IS_FATAL ANY)
# This SDK tool splits even quoted paths at spaces. Keep both arguments relative.
get_filename_component(dir "${OUTPUT}" DIRECTORY)
get_filename_component(name "${OUTPUT}" NAME)
execute_process(COMMAND "${SDK}/Resources/PiPLtool.exe" "${name}.rr" "${name}.rrc"
                WORKING_DIRECTORY "${dir}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${COMPILER}" /nologo /TC /EP /DMSWindows "${OUTPUT}.rrc"
                OUTPUT_FILE "${OUTPUT}.tmp" COMMAND_ERROR_IS_FATAL ANY)
file(SIZE "${OUTPUT}.tmp" bytes)
if(bytes LESS 32)
    message(FATAL_ERROR "PiPL resource compilation produced no data")
endif()
file(RENAME "${OUTPUT}.tmp" "${OUTPUT}")
