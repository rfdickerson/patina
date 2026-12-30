cmake_minimum_required(VERSION 3.25)
project(Patina VERSION 0.7.0 LANGUAGES CXX)
find_package(nlohmann_json CONFIG REQUIRED)
find_path(STB_INCLUDE stb_image_write.h PATH_SUFFIXES stb REQUIRED)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(PATINA_OUTPUTS src/outputs_linux.cpp)
else()
  set(PATINA_OUTPUTS src/outputs.cpp)
endif()
add_executable(patina
  src/main.cpp src/assist.cpp src/discovery.cpp ${PATINA_OUTPUTS} src/delivery.cpp
  src/pipe.cpp src/session.cpp src/source.cpp src/glb.cpp src/atlas.cpp
  src/recipe.cpp src/bake.cpp src/occlusion.cpp src/preview.cpp src/skybox.cpp
  src/stencil.cpp src/decals.cpp src/relief.cpp src/dds.cpp src/mipmap.cpp
  third_party/bc7enc/bc7enc.cpp)
target_compile_definitions(patina PRIVATE PATINA_VERSION="${PROJECT_VERSION}")
target_compile_features(patina PRIVATE cxx_std_23)
target_link_libraries(patina PRIVATE nlohmann_json::nlohmann_json)
target_include_directories(patina PRIVATE "${STB_INCLUDE}")
target_include_directories(patina SYSTEM PRIVATE third_party)
set_source_files_properties(third_party/bc7enc/bc7enc.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(patina PRIVATE src/patina.hpp)
if(MSVC)
  target_compile_options(patina PRIVATE /utf-8 /W4)
  target_compile_definitions(patina PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
include(CTest)
if(BUILD_TESTING)
  find_package(Python3 3.10 COMPONENTS Interpreter REQUIRED)
  add_test(NAME patina_mcp COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_sculta_mcp COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sculta_mcp.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_contract COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_patina.py" "$<TARGET_FILE:patina>")
  set_tests_properties(patina_mcp patina_sculta_mcp patina_contract PROPERTIES TIMEOUT 120)
endif()

# Emit a local configuration snippet. The build never edits the user's MCP clients.
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:patina>/patina-mcp.toml" CONTENT
"[mcp_servers.patina]
command = '$<TARGET_FILE:patina>'
args = ['mcp', '--root', '${CMAKE_CURRENT_SOURCE_DIR}']
")

install(TARGETS patina RUNTIME DESTINATION .)
install(FILES README.md ROADMAP.md AGENT_GUIDE.md DESTINATION .)
foreach(codec IN ITEMS bc7enc bcdec)
  install(FILES third_party/${codec}/LICENSE DESTINATION licenses RENAME "${codec}.txt")
endforeach()
install(DIRECTORY examples docs DESTINATION .)
install(FILES third_party/nlohmann-json.txt third_party/stb.txt DESTINATION licenses)
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_GENERATOR ZIP)
if(WIN32)
  set(CPACK_PACKAGE_FILE_NAME "Patina-${PROJECT_VERSION}-win64")
endif()
include(CPack)
