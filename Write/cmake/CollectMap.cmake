# Moves the Windows linker map out of the plugin payload into the build directory.
# MSBuild may write /MAP output next to the target instead of the requested path, and the
# packaged Windows64 folder must contain only Draw.4DX.
foreach(candidate IN LISTS CANDIDATES)
    if(EXISTS "${candidate}" AND NOT "${candidate}" STREQUAL "${DESTINATION}")
        file(COPY_FILE "${candidate}" "${DESTINATION}")
        file(REMOVE "${candidate}")
        message(STATUS "Moved linker map ${candidate} -> ${DESTINATION}")
    endif()
endforeach()
