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

add_library(dwl_vision STATIC
  vision/pixel_table.c
  vision/px_boundary.c
  vision/px_change.c
  vision/px_regions.c
)
target_include_directories(dwl_vision PUBLIC vision)
target_link_libraries(dwl_vision PUBLIC PNG::PNG)
target_compile_options(dwl_vision PRIVATE -Wall -Wextra -Wpedantic)

add_library(dwl_ocr STATIC
  ocr/client.c
  ocr/serialization.c
)
target_include_directories(dwl_ocr PUBLIC ocr)
target_link_libraries(dwl_ocr PUBLIC PkgConfig::LIBCURL PkgConfig::JSONC)
target_compile_options(dwl_ocr PRIVATE -Wall -Wextra -Wpedantic)

add_library(dwl_mm STATIC
  mm/ocr_memory.c
)
target_include_directories(dwl_mm PUBLIC mm)
target_link_libraries(dwl_mm PUBLIC OpenSSL::Crypto PkgConfig::JSONC PkgConfig::SQLITE)
target_compile_options(dwl_mm PRIVATE -Wall -Wextra -Wpedantic)

add_executable(dwl-ctl ocr/main.c)
target_link_libraries(dwl-ctl PRIVATE dwl_ocr dwl_mm)
target_compile_options(dwl-ctl PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS dwl_vision dwl_ocr dwl_mm dwl-ctl
  ARCHIVE DESTINATION lib
  RUNTIME DESTINATION bin
)
install(FILES
  vision/pixel_table.h
  vision/px_boundary.h
  vision/px_change.h
  vision/px_regions.h
  ocr/client.h
  ocr/serialization.h
  mm/ocr_memory.h
  DESTINATION include/dwl-ctl
)
