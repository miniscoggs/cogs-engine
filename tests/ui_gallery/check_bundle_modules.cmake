# Fails unless both the bundles WITH and WITHOUT hold the script module PRESENT, and only WITH
# holds MODULE.
function(expect_module bundle module expected)
    file(READ "${bundle}" text)
    string(FIND "${text}" "[\"${module}\"] = " position)
    if(position LESS 0)
        set(found FALSE)
    else()
        set(found TRUE)
    endif()
    if(NOT found STREQUAL expected)
        message(FATAL_ERROR "${bundle}: holds ${module}: ${found}, expected ${expected}")
    endif()
endfunction()

expect_module("${WITH}" "${PRESENT}" TRUE)
expect_module("${WITHOUT}" "${PRESENT}" TRUE)
expect_module("${WITH}" "${MODULE}" TRUE)
expect_module("${WITHOUT}" "${MODULE}" FALSE)
