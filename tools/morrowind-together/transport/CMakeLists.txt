cmake_minimum_required(VERSION 3.16)
# Can run independently of all OpenMW renderer dependencies.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MorrowindTogetherTransport LANGUAGES CXX)
    enable_testing()
endif()
get_filename_component(MT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
list(PREPEND CMAKE_MODULE_PATH "${MT_ROOT}/cmake")
find_package(RakNet REQUIRED)
add_library(morrowind-together-transport STATIC
    "${MT_ROOT}/components/openmw-mp/Packets/BasePacket.cpp"
    "${MT_ROOT}/components/openmw-mp/Packets/RefIdCodec.cpp"
    "${MT_ROOT}/components/openmw-mp/Packets/EsmEffectCodec.cpp")
target_compile_features(morrowind-together-transport PUBLIC cxx_std_20)
target_include_directories(morrowind-together-transport PUBLIC "${MT_ROOT}")
target_link_libraries(morrowind-together-transport PUBLIC RakNet::RakNet)
add_executable(morrowind-together-packet-test packet_test.cpp)
target_link_libraries(morrowind-together-packet-test PRIVATE morrowind-together-transport)
add_test(NAME morrowind-together-packet-test COMMAND morrowind-together-packet-test)

# Test the genuine OpenMW 0.51.0 RefId implementation without the renderer.
# In a full engine build use its existing component library to avoid duplicate symbols.
if(TARGET components)
    target_link_libraries(morrowind-together-transport PUBLIC components)
else()
    target_sources(morrowind-together-transport PRIVATE
        "${MT_ROOT}/components/esm/refid.cpp"
        "${MT_ROOT}/components/esm/stringrefid.cpp"
        "${MT_ROOT}/components/esm/formid.cpp"
        "${MT_ROOT}/components/esm/generatedrefid.cpp"
        "${MT_ROOT}/components/esm/indexrefid.cpp"
        "${MT_ROOT}/components/esm/esm3exteriorcellrefid.cpp")
endif()
add_executable(morrowind-together-refid-test refid_test.cpp)
target_link_libraries(morrowind-together-refid-test PRIVATE morrowind-together-transport)
add_test(NAME morrowind-together-refid-test COMMAND morrowind-together-refid-test)

if(WIN32)
    target_compile_definitions(morrowind-together-transport PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
add_executable(morrowind-together-esm-test esm_test.cpp)
target_link_libraries(morrowind-together-esm-test PRIVATE morrowind-together-transport)
add_test(NAME morrowind-together-esm-test COMMAND morrowind-together-esm-test)

add_executable(mt-transfer-test transfer_test.cpp)
target_link_libraries(mt-transfer-test PRIVATE morrowind-together-transport)
add_test(NAME mt-transfer-test COMMAND mt-transfer-test)

add_executable(mt-pose-test pose_test.cpp)
target_link_libraries(mt-pose-test PRIVATE morrowind-together-transport)
add_test(NAME mt-pose-test COMMAND mt-pose-test)

add_executable(mt-quest-test quest_test.cpp)
target_link_libraries(mt-quest-test PRIVATE morrowind-together-transport)
add_test(NAME mt-quest-test COMMAND mt-quest-test)

# Filesystem-only tests; no engine or network dependency.
add_executable(mt-save-checkpoint-test save_checkpoint_test.cpp)
target_compile_features(mt-save-checkpoint-test PRIVATE cxx_std_20)
target_include_directories(mt-save-checkpoint-test PRIVATE "${MT_ROOT}")
add_test(NAME mt-save-checkpoint-test COMMAND mt-save-checkpoint-test)
