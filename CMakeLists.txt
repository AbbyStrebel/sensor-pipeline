# Top-level ESP-IDF project definition.
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(sensor_pipeline)

file(WRITE "${CMAKE_BINARY_DIR}/build_provenance.json"
  "{\n"
  "  \"schema_version\": 1,\n"
  "  \"project\": \"${CMAKE_PROJECT_NAME}\",\n"
  "  \"target\": \"${IDF_TARGET}\",\n"
  "  \"idf_version\": \"${IDF_VER}\"\n"
  "}\n"
)
