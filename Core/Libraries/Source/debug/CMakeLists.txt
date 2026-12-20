set(DEBUG_SRC
    "Include/rtsdebug/debug_cmd.h"
    "Include/rtsdebug/debug_debug.h"
    "Include/rtsdebug/debug_doc.h"
    "Include/rtsdebug/debug_io.h"
    "Include/rtsdebug/debug_macro.h"
    "Include/rtsdebug/debug_stack.h"
    "Include/rtsdebug/debug.h"
    "Include/rtsdebug/debug_types.h"
    "debug_cmd.cpp"
    "debug_debug.cpp"
    "debug_except.cpp"
    "debug_getdefaultcommands.cpp"
    "debug_internal.cpp"
    "debug_io_con.cpp"
    "debug_io_flat.cpp"
    "debug_io_net.cpp"
    "debug_io_ods.cpp"
    "debug_stack.cpp"
    "internal_except.h"
    "internal_io.h"
    "internal.h"
)

if(NOT WIN32)
    list(REMOVE_ITEM DEBUG_SRC debug_except.cpp debug_internal.cpp debug_io_con.cpp
        debug_io_net.cpp debug_io_ods.cpp debug_stack.cpp internal_except.h)
    list(APPEND DEBUG_SRC debug_native.cpp native_support.h)
endif()

add_library(core_debug STATIC)

target_sources(core_debug PRIVATE ${DEBUG_SRC})

if(MSVC)
    target_include_directories(core_debug PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Include)
else()
    # libstdc++ also has <debug/debug.h>; project headers use quoted includes.
    target_compile_options(core_debug PUBLIC "SHELL:-iquote ${CMAKE_CURRENT_SOURCE_DIR}/Include")
endif()

target_precompile_headers(core_debug PRIVATE
    [["Precompiled/precompiled.h"]] # Must be first
    "Include/rtsdebug/debug.h"
    "internal.h"
    "internal_io.h"
)

target_link_libraries(core_debug PRIVATE
    depsi_always # Gives force included headers. Link early.
    core_config
    deps_utility
    stlport
)

if(NOT WIN32)
    target_link_libraries(core_debug PRIVATE ${CMAKE_DL_LIBS})
endif()

# dladdr can only name application frames present in the dynamic symbol table.
# Executables that want symbolized native stack traces opt in; ENABLE_EXPORTS maps
# to -rdynamic with GNU ld/lld and to ld64's default executable exports on macOS,
# so no linker-specific flag leaks into every core_debug consumer.
function(rts_export_debug_symbols target)
    if(NOT WIN32)
        set_target_properties(${target} PROPERTIES ENABLE_EXPORTS ON)
    endif()
endfunction()

if(WIN32)
    target_precompile_headers(core_debug PRIVATE "internal_except.h" <windows.h>)
endif()
