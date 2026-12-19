find_package(Vulkan REQUIRED)
find_program(C4_GLSLC_EXECUTABLE NAMES glslc REQUIRED)

set(C4_VULKAN_SHADER_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
set(C4_VULKAN_SHADER_BINARIES)
foreach(shader IN ITEMS raster.vert raster.frag compose.frag rt.comp temporal.comp fullscreen.vert rt_upsample.comp post_temporal.frag)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}")
    set(binary "${C4_VULKAN_SHADER_BUILD_DIR}/${shader}.spv")
    set(shader_dependencies "${source}")
    if(shader STREQUAL "raster.vert" OR shader STREQUAL "raster.frag" OR shader STREQUAL "compose.frag")
        list(APPEND shader_dependencies
            "${PROJECT_SOURCE_DIR}/src/rendering/material_normal.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/material_fixed.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/material_bloom.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/source_lighting.glsl")
    elseif(shader STREQUAL "fullscreen.vert")
        list(APPEND shader_dependencies "${PROJECT_SOURCE_DIR}/src/rendering/material_bloom.glsl")
    elseif(shader STREQUAL "rt.comp")
        list(APPEND shader_dependencies
            "${PROJECT_SOURCE_DIR}/src/rendering/material_normal.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/material_fixed.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_pbr.glsl")
    endif()
    if(shader STREQUAL "raster.frag")
        list(APPEND shader_dependencies
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_pbr.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_post.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_shadow.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_shadow_soft.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_environment.glsl")
    elseif(shader STREQUAL "compose.frag")
        list(APPEND shader_dependencies "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_post.glsl"
            "${PROJECT_SOURCE_DIR}/src/rendering/quality/quality_display.glsl")
    endif()
    add_custom_command(
        OUTPUT "${binary}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${C4_VULKAN_SHADER_BUILD_DIR}"
        COMMAND "${C4_GLSLC_EXECUTABLE}" --target-env=vulkan1.3
            -I "${PROJECT_SOURCE_DIR}/src/rendering" -MD -MF "${binary}.d"
            "${source}" -o "${binary}"
        DEPENDS ${shader_dependencies}
        DEPFILE "${binary}.d"
        VERBATIM)
    list(APPEND C4_VULKAN_SHADER_BINARIES "${binary}")
    if(shader STREQUAL "raster.vert")
        # Scene raster variant: TAA jitter and previous-frame positions for motion vectors.
        set(variant_binary "${C4_VULKAN_SHADER_BUILD_DIR}/raster_temporal.vert.spv")
        add_custom_command(
            OUTPUT "${variant_binary}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${C4_VULKAN_SHADER_BUILD_DIR}"
            COMMAND "${C4_GLSLC_EXECUTABLE}" --target-env=vulkan1.3 -DC4_TEMPORAL
                -I "${PROJECT_SOURCE_DIR}/src/rendering" -MD -MF "${variant_binary}.d"
                "${source}" -o "${variant_binary}"
            DEPENDS ${shader_dependencies}
            DEPFILE "${variant_binary}.d"
            VERBATIM)
        list(APPEND C4_VULKAN_SHADER_BINARIES "${variant_binary}")
    endif()
    if(shader STREQUAL "raster.frag")
        # Same source, fewer outputs: depth-only raster shadows (alpha-test discard
        # only) and single-attachment composition passes.
        foreach(variant IN ITEMS "raster_shadow;C4_SHADOW_DEPTH_ONLY" "raster_color;C4_COLOR_OUTPUT_ONLY")
            list(GET variant 0 variant_name)
            list(GET variant 1 variant_define)
            set(variant_binary "${C4_VULKAN_SHADER_BUILD_DIR}/${variant_name}.frag.spv")
            add_custom_command(
                OUTPUT "${variant_binary}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${C4_VULKAN_SHADER_BUILD_DIR}"
                COMMAND "${C4_GLSLC_EXECUTABLE}" --target-env=vulkan1.3 -D${variant_define}
                    -I "${PROJECT_SOURCE_DIR}/src/rendering" -MD -MF "${variant_binary}.d"
                    "${source}" -o "${variant_binary}"
                DEPENDS ${shader_dependencies}
                DEPFILE "${variant_binary}.d"
                VERBATIM)
            list(APPEND C4_VULKAN_SHADER_BINARIES "${variant_binary}")
        endforeach()
    endif()
endforeach()
add_custom_target(c4_vulkan_shaders DEPENDS ${C4_VULKAN_SHADER_BINARIES})

# Shaders added after 0.1.4 are compiled into the executable instead of installed: the 0.1.4 updater
# accepts only the six original shader files (ShaderStore.hpp).
set(C4_VULKAN_EMBEDDED_SHADERS
    raster_temporal.vert.spv raster_shadow.frag.spv raster_color.frag.spv post_temporal.frag.spv rt_upsample.comp.spv)
set(C4_VULKAN_INSTALLED_SHADERS)
set(C4_VULKAN_EMBEDDED_BINARIES)
foreach(binary IN LISTS C4_VULKAN_SHADER_BINARIES)
    get_filename_component(name "${binary}" NAME)
    if(name IN_LIST C4_VULKAN_EMBEDDED_SHADERS)
        list(APPEND C4_VULKAN_EMBEDDED_BINARIES "${binary}")
    else()
        list(APPEND C4_VULKAN_INSTALLED_SHADERS "${binary}")
    endif()
endforeach()
list(LENGTH C4_VULKAN_EMBEDDED_BINARIES embedded_count)
list(LENGTH C4_VULKAN_EMBEDDED_SHADERS embedded_expected)
if(NOT embedded_count EQUAL embedded_expected)
    message(FATAL_ERROR "Every embedded Vulkan shader must be a built shader")
endif()
set(C4_VULKAN_EMBEDDED_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/embedded_shaders.cpp")
string(REPLACE ";" "|" embedded_names "${C4_VULKAN_EMBEDDED_SHADERS}")
add_custom_command(
    OUTPUT "${C4_VULKAN_EMBEDDED_SOURCE}"
    COMMAND "${CMAKE_COMMAND}" "-DDIRECTORY=${C4_VULKAN_SHADER_BUILD_DIR}" "-DNAMES=${embedded_names}"
        "-DOUTPUT=${C4_VULKAN_EMBEDDED_SOURCE}" -P "${CMAKE_CURRENT_SOURCE_DIR}/embed_spirv.cmake"
    DEPENDS ${C4_VULKAN_EMBEDDED_BINARIES} "${CMAKE_CURRENT_SOURCE_DIR}/embed_spirv.cmake"
    VERBATIM)

add_library(citroen_vulkan STATIC
    VulkanScene.cpp raytracing.cpp VulkanRasterTarget.cpp SourceComposite.cpp quality.cpp VulkanDispatch.cpp
    ShaderStore.cpp "${C4_VULKAN_EMBEDDED_SOURCE}")
add_dependencies(citroen_vulkan c4_vulkan_shaders)
target_include_directories(citroen_vulkan PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_include_directories(citroen_vulkan SYSTEM PUBLIC ${Vulkan_INCLUDE_DIRS})
target_compile_definitions(citroen_vulkan PUBLIC VK_NO_PROTOTYPES)
target_link_libraries(citroen_vulkan PRIVATE
    ${C4_SDL_TARGET} native_assets native_materials native_quality c4_game_ui c4_warnings)
target_compile_definitions(citroen_vulkan PRIVATE
    C4_VULKAN_SHADER_BUILD_DIR="${C4_VULKAN_SHADER_BUILD_DIR}")

install(FILES ${C4_VULKAN_INSTALLED_SHADERS}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/citroen-c4-robot/shaders/vulkan")
