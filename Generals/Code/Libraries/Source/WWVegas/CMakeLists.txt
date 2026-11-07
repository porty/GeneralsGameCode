# Interface libraries to set common defines and includes, avoid duplication later
add_library(g_wwcommon INTERFACE)

target_link_libraries(g_wwcommon INTERFACE
    core_wwcommon
)

target_include_directories(g_wwcommon INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_subdirectory(WWAudio)
add_subdirectory(WW3D2)
add_subdirectory(WWDownload)

# Helpful interface to bundle the ww modules together.
add_library(g_wwvegas INTERFACE)

target_include_directories(g_wwvegas INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# The renderer (Direct3D 8) is not part of native builds' engine link; its
# headers stay reachable through the include directories above. Windows keeps
# the original link order.
if(WIN32)
    target_link_libraries(g_wwvegas INTERFACE
        core_wwvegas
        g_ww3d2
        g_wwdownload
    )
else()
    target_link_libraries(g_wwvegas INTERFACE
        core_wwvegas
        g_wwdownload
    )
endif()
