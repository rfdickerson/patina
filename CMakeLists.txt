cmake_minimum_required(VERSION 3.25)
project(Patina VERSION 1.1.0 LANGUAGES CXX)
find_package(nlohmann_json CONFIG REQUIRED)
find_path(STB_INCLUDE stb_image_write.h PATH_SUFFIXES stb REQUIRED)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(PATINA_OUTPUTS src/outputs_linux.cpp)
else()
  set(PATINA_OUTPUTS src/outputs.cpp)
endif()
add_executable(patina
  src/main.cpp src/assist.cpp src/discovery.cpp ${PATINA_OUTPUTS} src/delivery.cpp src/single_texture.cpp
  src/pipe.cpp src/session.cpp src/pipeline.cpp src/source.cpp src/glb.cpp src/atlas.cpp
  src/recipe.cpp src/bake.cpp src/occlusion.cpp src/preview.cpp src/skybox.cpp
  src/stencil.cpp src/decals.cpp src/relief.cpp src/dds.cpp src/mipmap.cpp
  third_party/bc7enc/bc7enc.cpp)
target_compile_definitions(patina PRIVATE PATINA_VERSION="${PROJECT_VERSION}")
target_compile_features(patina PRIVATE cxx_std_23)
target_link_libraries(patina PRIVATE nlohmann_json::nlohmann_json)
option(PATINA_OPENCL "Enable experimental OpenCL ambient occlusion" OFF)
if(PATINA_OPENCL)
  find_package(OpenCL 1.2 REQUIRED)
  find_path(OPENCL_HPP_DIR CL/opencl.hpp HINTS ${OpenCL_INCLUDE_DIRS} REQUIRED)
  target_include_directories(patina SYSTEM PRIVATE "${OPENCL_HPP_DIR}")
  target_link_libraries(patina PRIVATE OpenCL::OpenCL)
  target_sources(patina PRIVATE src/occlusion_opencl.cpp)
  target_compile_definitions(patina PRIVATE PATINA_OPENCL=1)
endif()
target_include_directories(patina PRIVATE "${STB_INCLUDE}")
target_include_directories(patina SYSTEM PRIVATE third_party)
set_source_files_properties(third_party/bc7enc/bc7enc.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(patina PRIVATE src/patina.hpp)
if(MSVC)
  # Both release ZIPs ship a single executable. Do not rely on an installed VC++ redist.
  set_property(TARGET patina PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_options(patina PRIVATE /utf-8 /W4)
  target_compile_definitions(patina PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
include(CTest)
if(BUILD_TESTING)
  find_package(Python3 3.10 COMPONENTS Interpreter REQUIRED)
  if(PATINA_OPENCL)
    add_test(NAME patina_opencl COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_opencl.py" "$<TARGET_FILE:patina>")
    set_tests_properties(patina_opencl PROPERTIES LABELS gpu TIMEOUT 120)
  else()
    add_test(NAME patina_ao_backend COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_opencl.py" "$<TARGET_FILE:patina>" --cpu-only)
    set_tests_properties(patina_ao_backend PROPERTIES TIMEOUT 60)
  endif()
  add_test(NAME patina_mcp COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_sculta_mcp COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sculta_mcp.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_contract COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_patina.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_godot_glb COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_godot_glb.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_projection COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_projection_diagnostics.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_materials COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_smart_materials.py" "$<TARGET_FILE:patina>")
  add_test(NAME patina_pipeline COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_pipeline.py" "$<TARGET_FILE:patina>")
  set_tests_properties(patina_mcp patina_sculta_mcp patina_contract patina_godot_glb
    patina_projection patina_materials patina_pipeline PROPERTIES TIMEOUT 120)
  if(Python3_VERSION VERSION_GREATER_EQUAL "3.11")
    add_test(NAME patina_registration COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_registration.py" "$<TARGET_FILE:patina>")
    set_tests_properties(patina_registration PROPERTIES TIMEOUT 120)
  endif()
  set(PATINA_GODOT_EXECUTABLE "" CACHE FILEPATH "Optional Godot 4 editor for headless import tests")
  if(PATINA_GODOT_EXECUTABLE)
    add_test(NAME patina_godot_import COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_godot_import.py" "$<TARGET_FILE:patina>"
      "${PATINA_GODOT_EXECUTABLE}")
    set_tests_properties(patina_godot_import PROPERTIES TIMEOUT 180)
  endif()
endif()

# Build-local snippets only. Registration is opt-in and ZIPs must be relocatable.
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:patina>/patina-mcp.toml" CONTENT
"[mcp_servers.patina]
command = \"$<TARGET_FILE:patina>\"
args = [\"mcp\", \"--root\", \"${CMAKE_CURRENT_SOURCE_DIR}\"]
tool_timeout_sec = 600
")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:patina>/patina-mcp.json" CONTENT
"{\"mcpServers\":{\"patina\":{\"type\":\"stdio\",\"command\":\"$<TARGET_FILE:patina>\",\"args\":[\"mcp\",\"--root\",\"${CMAKE_CURRENT_SOURCE_DIR}\"]}}}
")

install(TARGETS patina RUNTIME DESTINATION .)
install(FILES README.md REFERENCE.md ROADMAP.md AGENT_GUIDE.md RELEASING.md LICENSE ASSETS.md RUNTIME.md
        vcpkg.json register_mcp.py DESTINATION .)
install(DIRECTORY tests scripts DESTINATION . FILES_MATCHING PATTERN "*.py" PATTERN "*.gd"
        PATTERN "__pycache__" EXCLUDE)
# The downloadable Lido study uses the production rasterizer to measure overlap.
install(FILES scripts/uv_probe.cpp DESTINATION scripts)
install(FILES src/uv_raster.hpp src/patina.hpp DESTINATION src)
foreach(codec IN ITEMS bc7enc bcdec)
  install(FILES third_party/${codec}/LICENSE DESTINATION licenses RENAME "${codec}.txt")
endforeach()
install(DIRECTORY examples docs DESTINATION . PATTERN ".godot" EXCLUDE PATTERN ".nojekyll" EXCLUDE
        PATTERN "__pycache__" EXCLUDE)
install(FILES third_party/nlohmann-json.txt third_party/stb.txt DESTINATION licenses)
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_GENERATOR ZIP)
if(WIN32)
  set(CPACK_PACKAGE_FILE_NAME "Patina-${PROJECT_VERSION}-win64")
endif()
include(CPack)
