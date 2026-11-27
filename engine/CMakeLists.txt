cmake_minimum_required(VERSION 3.22)
project(br_assets LANGUAGES C CXX)
set(vendor "${CMAKE_CURRENT_SOURCE_DIR}/../tools/vendor")
add_library(br_ooxml STATIC
    ${vendor}/miniz/miniz.c ${vendor}/miniz/miniz_tinfl.c ${vendor}/miniz/miniz_zip.c
    ${vendor}/pugixml/pugixml.cpp)
set_target_properties(br_ooxml PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(br_ooxml PUBLIC ${vendor}/miniz ${vendor}/pugixml)
target_compile_definitions(br_ooxml PUBLIC MINIZ_NO_DEFLATE_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES PUGIXML_NO_XPATH)
add_library(br_assets STATIC archive.cpp landscape.cpp models.cpp scene.cpp workbook.cpp rules.cpp
    nav.cpp catalog.cpp sim.cpp ai.cpp
    ../tools/blast_buffer.c ../tools/vendor/blast/blast.c)
set_target_properties(br_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(br_assets PUBLIC cxx_std_20)
target_include_directories(br_assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(br_assets PRIVATE br_ooxml)
if(ANDROID)
    # Measure the native engine with its production optimizer and debug symbols.
    target_compile_options(br_assets PRIVATE "$<$<CONFIG:Debug>:-O2>")
endif()
if(NOT ANDROID)
    add_executable(check_skirmish ../tests/native_skirmish.cpp)
    target_link_libraries(check_skirmish PRIVATE br_assets)
endif()
add_executable(check_rules EXCLUDE_FROM_ALL ../tests/native_rules.cpp)
add_executable(check_match EXCLUDE_FROM_ALL ../tests/native_match.cpp)
target_link_libraries(check_match PRIVATE br_assets)
target_link_libraries(check_rules PRIVATE br_assets)
