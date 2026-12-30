# 007: Nightfire (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(nightfire LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

include(cmake/image_module.cmake)

# the number RetroWars's files are made as is in the import and in the game, which tells who in a match has old ones
file(STRINGS tools/retrowars/import_retrowars.py MADE_THERE REGEX "^MADE_AS = [0-9]+")
file(STRINGS src/game/pc_content.h MADE_HERE REGEX "kRetroMadeNow = [0-9]+")
string(REGEX MATCH "[0-9]+" MADE_THERE "${MADE_THERE}")
string(REGEX REPLACE ".*kRetroMadeNow = ([0-9]+).*" "\\1" MADE_HERE "${MADE_HERE}")
if(NOT MADE_THERE STREQUAL MADE_HERE)
    message(FATAL_ERROR "import_retrowars.py makes them as ${MADE_THERE}, pc_content.h has ${MADE_HERE}")
endif()

# changes the recompiled code where a hook would not do (src/common/code_patches.h)
add_executable(patch_code tools/patch_code/main.cpp src/common/code_patches.cpp)
target_include_directories(patch_code PRIVATE src)

# what the hooks allocate in guest memory stays allocated when a saved state is put back (common/save_keep.h)
file(GLOB HOOK_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/game/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/game/fpsfixes/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/common/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/driving/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/driving/fpsfixes/*.cpp)
set_property(SOURCE ${HOOK_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS AllocSystem=AllocHost)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/(game|driving|launcher)/")
# SDL's headers go to the gyro code and the compiler window too (SDL is linked LINK_ONLY)
set_source_files_properties(src/common/gyro.cpp src/app/game_code.cpp
                            PROPERTIES INCLUDE_DIRECTORIES "${sdl3_SOURCE_DIR}/include")
# src/d3d, src/dsound and src/audio replace the SDK's Direct3D, renderers, render thread, DirectSound and audio
# output; src/app and src/kernel its code builder, game check, settings file and relaunch, which go through nightfire.exe, and its
# memory and kernel objects, for save states; src/gpu
# its Vulkan loader, with what FSR calls, and its texture packs, with a folder for HD Textures
list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX "/(xdk/dsound|xdk/d3d8|gpu/d3d12|gpu/d3d11|gpu/vulkan|gpu/vulkan_api|gpu/backend_common|gpu/render_thread|gpu/texturedumper|audio/xaudio2|app/game_code|app/game_files|app/settings|kernel/boot|kernel/memory|kernel/objects)\\.cpp$")

# AMD FSR 3, built from the open source AMD FSR SDK in third_party/fidelityfx with the glue in src/gpu/fsr; its
# shaders go to the FSR folder beside the exe, compiled when first used
set(FFX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fidelityfx)
set(FFX_DEFINES FFX_BACKEND_DX12 FFX_UPSCALER FFX_FRAMEGENERATION NOMINMAX)
file(GLOB_RECURSE FFX_SOURCES CONFIGURE_DEPENDS ${FFX_DIR}/*.cpp)
add_library(fidelityfx STATIC ${FFX_SOURCES})
target_include_directories(fidelityfx PRIVATE ${FFX_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/fsr
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(fidelityfx PRIVATE FFX_UPSCALER FFX_FRAMEGENERATION NOMINMAX UNICODE _UNICODE
    _CRT_SECURE_NO_WARNINGS)
# ffx_message.cpp uses FFX_UNUSED without including the header that defines it
target_compile_options(fidelityfx PRIVATE -w -include ${FFX_DIR}/api/internal/ffx_util.h)
target_link_libraries(fidelityfx PRIVATE Vulkan::Headers)
# Direct3D 12's and Vulkan's backends in one build: the Vulkan sources call Vulkan by name through vulkan_api, and
# each backend's API entry points carry its name, src/gpu/fsr/backends.cpp picking between them
set(FFX_VK_SOURCES ${FFX_SOURCES})
list(FILTER FFX_VK_SOURCES INCLUDE REGEX "/vk/")
set(FFX_DX12_SOURCES ${FFX_SOURCES})
list(FILTER FFX_DX12_SOURCES EXCLUDE REGEX "/vk/")
set_property(SOURCE ${FFX_DX12_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS FFX_BACKEND_DX12)
set_property(SOURCE ${FFX_VK_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS FFX_BACKEND_VK)
set_property(SOURCE ${FFX_VK_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
    -include ${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/fsr/ffx_vulkan.h)
foreach(backend dx12 vk)
    string(TOUPPER ${backend} suffix)
    foreach(entry CreateBackend GetDevice GetResourceSizeFromDescription GetBackendContextGpuMemoryUsage)
        set_property(SOURCE ${FFX_DIR}/backend/${backend}/ffx_backends_${backend}.cpp APPEND PROPERTY
            COMPILE_DEFINITIONS ${entry}=${entry}${suffix})
    endforeach()
endforeach()
# the Vulkan frame generation swap chain's names its Direct3D 12 one has too
set(FFX_VK_SWAPCHAIN_SOURCES ${FFX_VK_SOURCES})
list(FILTER FFX_VK_SWAPCHAIN_SOURCES INCLUDE REGEX "/framegeneration/")
foreach(name ffxProvider_Fsr3FrameGenerationSwapChain ffxWaitForPresents ffxFrameInterpolationUiComposition
        s_uiCompositionPipeline s_uiCompositionPremulPipeline s_debugPacingPipeline s_debugPacingFrameIndex)
    set_property(SOURCE ${FFX_VK_SWAPCHAIN_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS ${name}=${name}VK)
endforeach()
file(GLOB FSR_GLUE_SOURCES CONFIGURE_DEPENDS src/gpu/fsr/*.cpp)
list(APPEND XBE_HOST_SOURCES ${FSR_GLUE_SOURCES})
set_source_files_properties(src/gpu/fsr.cpp ${FSR_GLUE_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-isystem;${FFX_DIR};-I${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/fsr" COMPILE_DEFINITIONS "${FFX_DEFINES}")
file(GLOB_RECURSE FSR_SHADERS RELATIVE ${FFX_DIR} CONFIGURE_DEPENDS
    ${FFX_DIR}/api/internal/gpu/*
    ${FFX_DIR}/upscalers/fsr3/include/gpu/*
    ${FFX_DIR}/upscalers/fsr3/internal/shaders/*
    ${FFX_DIR}/framegeneration/fsr3/include/gpu/*
    ${FFX_DIR}/framegeneration/fsr3/internal/shaders/*)
foreach(file ${FSR_SHADERS})
    configure_file(${FFX_DIR}/${file} ${CMAKE_BINARY_DIR}/FSR/shaders/${file} COPYONLY)
endforeach()
configure_file(${FFX_DIR}/license.txt ${CMAKE_BINARY_DIR}/FSR/license.txt COPYONLY)
# the library piano's notes (src/game/piano.cpp): Salamander Grand Piano, CC BY 3.0
file(GLOB PIANO_NOTES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/salamander_piano/*)
foreach(file ${PIANO_NOTES})
    get_filename_component(name ${file} NAME)
    configure_file(${file} ${CMAKE_BINARY_DIR}/sounds/piano/${name} COPYONLY)
endforeach()
# the hit sound (src/game/impacts.cpp), beside the exe
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/third_party/hitmarker/hitmarker.wav ${CMAKE_BINARY_DIR}/hitmarker.wav COPYONLY)
# the match knife's sounds (src/game/pc_gun_sounds.cpp), from Pixabay
foreach(name draw-03 slash stab-1 swish)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/third_party/knife_sounds/${name}.wav ${CMAKE_BINARY_DIR}/sounds/knife/${name}.wav COPYONLY)
endforeach()
# Bomb Defusal's announcer (src/game/bomb_announce.cpp), made by tools/announcer/make_announcer.py
foreach(name planted defused_mi6 defused_phoenix phoenix_wins mi6_wins half_time match_point)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/announcer/${name}.wav ${CMAKE_BINARY_DIR}/sounds/announcer/${name}.wav COPYONLY)
endforeach()
# the multiplayer knife (src/game/knife.cpp): M9 Bayonet by Michael Karel, CC BY 4.0
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/third_party/m9_knife/knife.pcg ${CMAKE_BINARY_DIR}/models/knife.pcg COPYONLY)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/third_party/m9_knife/README.txt ${CMAKE_BINARY_DIR}/models/knife-licence.txt COPYONLY)
# the grapple gun (src/game/pc_guns.cpp), made by tools/gadgets/make_grapple_gun.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/grapple.pcg ${CMAKE_BINARY_DIR}/models/grapple.pcg COPYONLY)
# the phone gadget (src/game/phone_model.cpp), made by tools/gadgets/make_phone.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/phone.pcg ${CMAKE_BINARY_DIR}/models/phone.pcg COPYONLY)
# Phoenix Base's chart table (src/game/chart_table.cpp), made by tools/chart_table/make_table.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/chart_table.pcg ${CMAKE_BINARY_DIR}/models/chart_table.pcg COPYONLY)
# Night Shift's hologram tables (src/game/holo_table.cpp), made by tools/holo_table/make_table.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/holo_tables.pcg ${CMAKE_BINARY_DIR}/models/holo_tables.pcg COPYONLY)
# the computers on its offices' desks (src/game/office_desk.cpp), made by tools/office_desk/make_desk.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/office_desk.pcg ${CMAKE_BINARY_DIR}/models/office_desk.pcg COPYONLY)
# the consoles in Sub Pen's submarines (src/game/sub_pen.cpp), made by tools/sub_pen_consoles/make_consoles.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/sub_pen.pcg ${CMAKE_BINARY_DIR}/models/sub_pen.pcg COPYONLY)
# Phoenix Base's control room and its jetties' stripes (src/game/control_room.cpp), made by tools/control_room/make_room.py
foreach(name control_room control_room_screens jetty_stripes)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/${name}.pcg ${CMAKE_BINARY_DIR}/models/${name}.pcg COPYONLY)
endforeach()
# the laser in Equinox (src/game/space_laser.cpp), made by tools/space_laser/make_laser.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/space_laser.pcg ${CMAKE_BINARY_DIR}/models/space_laser.pcg COPYONLY)
# Countdown's screens (src/game/countdown_screens.cpp), made by tools/countdown_screens/make_screens.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/countdown_screens.pcg ${CMAKE_BINARY_DIR}/models/countdown_screens.pcg COPYONLY)
# the Decryptor (src/game/decryptor_model.cpp), made by tools/gadgets/make_decryptor.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/decryptor.pcg ${CMAKE_BINARY_DIR}/models/decryptor.pcg COPYONLY)
# Bomb Defusal's bomb and pliers (src/game/bomb_props.cpp), made by tools/gadgets/make_bomb.py, its defuse kit by
# make_defuse_kit.py, the antenna and its wreck by make_dish.py and make_dish_wreck.py, the radio post by make_bomb_site.py
foreach(name bomb pliers defuse_kit dish dish_wreck bomb_site bomb_site_wreck)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/${name}.pcg ${CMAKE_BINARY_DIR}/models/${name}.pcg COPYONLY)
endforeach()
# the SG 552s and the timed charge (src/game/weapon_models.cpp), made by tools/gadgets/make_weapons.py; the exploding
# arrow's head by make_exp_arrow.py
foreach(name sg552 sg552_arctic timed_charge delta_repeater delta_repeater_exp spas12 mgl mp9 mp5k scorpion sentinel xm29)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/${name}.pcg ${CMAKE_BINARY_DIR}/models/${name}.pcg COPYONLY)
endforeach()
# a match's medic box (src/game/medic_box.cpp), made by tools/gadgets/make_medic_box.py
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/medic_box.pcg ${CMAKE_BINARY_DIR}/models/medic_box.pcg COPYONLY)
# the wall keypads (src/game/keypad_model.cpp) and the proximity grenade (weapon_models.cpp), made by
# tools/gadgets/make_keypads.py and make_proximity_grenade.py
foreach(name keypads proximity_grenade)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/data/${name}.pcg ${CMAKE_BINARY_DIR}/models/${name}.pcg COPYONLY)
endforeach()
# the starter shaders (src/d3d/shader_store.h): pipeline keys and templates from the seed tour, tools/shader_seed.py
file(GLOB SHADER_SEEDS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaderseed/*.seed)
foreach(file ${SHADER_SEEDS})
    get_filename_component(name ${file} NAME)
    configure_file(${file} ${CMAKE_BINARY_DIR}/shaderseed/${name} COPYONLY)
endforeach()

# the effects' and passes' shaders (src/d3d/effect_shaders.h), compiled here for both runtimes to carry: a first start
# compiled them for a minute behind a black screen
add_executable(effect_shaders tools/effect_shaders/main.cpp src/d3d/effect_shaders.cpp
    ${XBE_SDK_DIR}/runtime/gpu/shaders.cpp ${XBE_SDK_DIR}/runtime/gpu/spirv.cpp)
target_include_directories(effect_shaders PRIVATE src ${XBE_SDK_DIR}/runtime)
target_compile_definitions(effect_shaders PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(effect_shaders PRIVATE d3dcompiler)
set(EFFECTS_BUILT ${CMAKE_CURRENT_BINARY_DIR}/effect_shaders.bin)
add_custom_command(OUTPUT ${EFFECTS_BUILT}
    COMMAND effect_shaders ${EFFECTS_BUILT} ${XBE_DXC_DIR}
    DEPENDS effect_shaders
    COMMENT "Compiling the effects' shaders"
    VERBATIM)
add_custom_target(effects_built DEPENDS ${EFFECTS_BUILT})
set_source_files_properties(src/d3d/effect_shaders_built.cpp PROPERTIES
    COMPILE_DEFINITIONS "EFFECTS_BUILT=\"${EFFECTS_BUILT}\"" OBJECT_DEPENDS ${EFFECTS_BUILT})

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/driving.toml)
file(STRINGS config/driving.toml DRIVING_PARTITIONS REGEX "^partitions *=")
string(REGEX MATCH "[0-9]+" DRIVING_PARTITIONS "${DRIVING_PARTITIONS}")

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_image_module(nightfire default.xbe game.toml ${GAME_PARTITIONS} game)
# the driving missions, a second engine the game launches as its own image
add_image_module(driving Driving.xbe driving.toml ${DRIVING_PARTITIONS} driving)
add_dependencies(nightfire effects_built)
add_dependencies(driving effects_built)
target_link_libraries(nightfire PRIVATE fidelityfx)
target_link_libraries(driving PRIVATE fidelityfx)

# nightfire.exe starts either image's runtime
add_executable(launcher WIN32 src/launcher/main.cpp)
set_target_properties(launcher PROPERTIES OUTPUT_NAME nightfire)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE)
target_link_options(launcher PRIVATE -fuse-ld=lld)
add_dependencies(launcher nightfire driving)
# narrow paths are UTF-8, so the game runs from a folder of any name; a process has its executable's code page
target_sources(launcher PRIVATE src/launcher/utf8.manifest)
target_sources(xbe_recomp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/launcher/utf8.manifest)

# build_info.h for the version resource, rewritten only when the commit changes
find_package(Git QUIET)
set(BUILD_INFO ${CMAKE_CURRENT_BINARY_DIR}/build_info.h)
add_custom_target(build_info
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${BUILD_INFO} -DGIT=${GIT_EXECUTABLE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_info.cmake
    BYPRODUCTS ${BUILD_INFO}
    VERBATIM)
set_source_files_properties(src/common/version.rc PROPERTIES
    INCLUDE_DIRECTORIES ${CMAKE_CURRENT_BINARY_DIR} OBJECT_DEPENDS ${BUILD_INFO})
target_sources(launcher PRIVATE src/common/version.rc)
add_dependencies(launcher build_info)

# exe and window icon: the player's resources/icon.ico (resources/README.md), or the project's own placeholder
file(GLOB NIGHTFIRE_ICON CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.ico)
if(NOT NIGHTFIRE_ICON)
    set(NIGHTFIRE_ICON ${CMAKE_CURRENT_SOURCE_DIR}/src/common/placeholder.ico)
endif()
configure_file(src/common/icon.rc.in ${CMAKE_CURRENT_BINARY_DIR}/icon.rc @ONLY)
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/icon.rc PROPERTIES OBJECT_DEPENDS ${NIGHTFIRE_ICON})
target_sources(launcher PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/icon.rc)
