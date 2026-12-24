cmake_minimum_required(VERSION 3.20)
project(dwl_ctl VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PNG REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(JSONC REQUIRED IMPORTED_TARGET json-c)
pkg_check_modules(SQLITE REQUIRED IMPORTED_TARGET sqlite3)

add_library(dwl_recognition_vision STATIC
  recognition/vision/pixel_table.c
  recognition/vision/px_boundary.c
  recognition/vision/px_change.c
  recognition/vision/px_regions.c
)
target_include_directories(dwl_recognition_vision PUBLIC recognition/vision)
target_link_libraries(dwl_recognition_vision PUBLIC PNG::PNG)
target_compile_options(dwl_recognition_vision PRIVATE -Wall -Wextra -Wpedantic)

add_library(dwl_recognition_ocr STATIC
  recognition/ocr/client.c
  recognition/ocr/serialization.c
)
target_include_directories(dwl_recognition_ocr PUBLIC recognition/ocr)
target_link_libraries(dwl_recognition_ocr PUBLIC PkgConfig::LIBCURL PkgConfig::JSONC)
target_compile_options(dwl_recognition_ocr PRIVATE -Wall -Wextra -Wpedantic)

add_library(dwl_recognition_memory STATIC
  recognition/mm/ocr_memory.c
)
target_include_directories(dwl_recognition_memory PUBLIC recognition/mm)
target_link_libraries(dwl_recognition_memory PUBLIC OpenSSL::Crypto PkgConfig::JSONC PkgConfig::SQLITE)
target_compile_options(dwl_recognition_memory PRIVATE -Wall -Wextra -Wpedantic)

add_library(dwl_recognition_decision STATIC
  recognition/decision/plan.c
)
target_include_directories(dwl_recognition_decision PUBLIC recognition/decision)
target_link_libraries(dwl_recognition_decision PUBLIC PkgConfig::JSONC)
target_compile_options(dwl_recognition_decision PRIVATE -Wall -Wextra -Wpedantic)

add_executable(dwl-ctl recognition/ocr/main.c)
target_link_libraries(dwl-ctl PRIVATE dwl_recognition_ocr dwl_recognition_memory)
target_compile_options(dwl-ctl PRIVATE -Wall -Wextra -Wpedantic)

add_executable(dwl-decide recognition/decision/main.c)
target_link_libraries(dwl-decide PRIVATE dwl_recognition_ocr dwl_recognition_decision)
target_compile_options(dwl-decide PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS
  dwl_recognition_vision
  dwl_recognition_ocr
  dwl_recognition_memory
  dwl_recognition_decision
  dwl-ctl
  dwl-decide
  ARCHIVE DESTINATION lib
  RUNTIME DESTINATION bin
)
install(FILES
  recognition/vision/pixel_table.h
  recognition/vision/px_boundary.h
  recognition/vision/px_change.h
  recognition/vision/px_regions.h
  recognition/ocr/client.h
  recognition/ocr/serialization.h
  recognition/mm/ocr_memory.h
  recognition/decision/plan.h
  DESTINATION include/dwl-ctl/recognition
)
install(FILES
  recognition/ocr/result.schema.json
  DESTINATION share/dwl-ctl/schemas/ocr
)
install(FILES
  recognition/decision/result.schema.json
  DESTINATION share/dwl-ctl/schemas/decision
)
install(FILES
  recognition/vision/pixel_form.schema.json
  DESTINATION share/dwl-ctl/schemas/vision
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_library(dwl_input STATIC input/uinput.c)
  target_include_directories(dwl_input PUBLIC input)
  target_compile_options(dwl_input PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(dwl-input input/main.c)
  target_link_libraries(dwl-input PRIVATE dwl_input)
  target_compile_options(dwl-input PRIVATE -Wall -Wextra -Wpedantic)

  install(TARGETS dwl_input dwl-input
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
  )
  install(FILES input/uinput.h DESTINATION include/dwl-ctl/input)
  install(PROGRAMS capture/dwl-capture DESTINATION bin)
endif()
