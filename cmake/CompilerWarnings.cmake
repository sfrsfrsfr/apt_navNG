# Interface target carrying the project's warning flags.
# Link it PRIVATE to own targets only (never to third-party code).

add_library(aptnav_warnings INTERFACE)
add_library(AptNav::warnings ALIAS aptnav_warnings)

option(APTNAV_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(MSVC)
    target_compile_options(aptnav_warnings INTERFACE /W4 /permissive- /utf-8)
    if(APTNAV_WARNINGS_AS_ERRORS)
        target_compile_options(aptnav_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(aptnav_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual)
    if(APTNAV_WARNINGS_AS_ERRORS)
        target_compile_options(aptnav_warnings INTERFACE -Werror)
    endif()
endif()
