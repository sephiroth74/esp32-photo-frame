cmake_minimum_required(VERSION 3.20)
project(photoframe_core C CXX)

option(PF_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# No fused multiply-add: results must be the same on Mac, browser and board.
add_compile_options(-ffp-contract=off -Wall -Wextra)
if(PF_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -g)
  add_link_options(-fsanitize=address,undefined)
endif()

find_program(PF_PYTHON python3 REQUIRED DOC "Python with Pillow, to generate texts and fonts") # the first on PATH, as in the terminal
set(PF_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(PF_I18N ${CMAKE_CURRENT_SOURCE_DIR}/../i18n)
add_custom_command(
  OUTPUT ${PF_GENERATED}/pf_strings.h ${PF_GENERATED}/pf_strings.cpp
  COMMAND ${PF_PYTHON} ${PF_I18N}/generate.py --cpp ${PF_GENERATED} --locale en --locale it
  DEPENDS ${PF_I18N}/generate.py ${PF_I18N}/en.json ${PF_I18N}/it.json
  VERBATIM)

set(PF_FONT "ubuntu" CACHE STRING "Display font: a folder of core/fonts, or the path of another folder")
file(GLOB PF_FONT_FILES CONFIGURE_DEPENDS fonts/${PF_FONT}/*.?tf ${PF_FONT}/*.?tf)
add_custom_command(
  OUTPUT ${PF_GENERATED}/pf_fonts.cpp
  COMMAND ${PF_PYTHON} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_fonts.py --font ${PF_FONT} --ppi 128 --ppi 282
          --output ${PF_GENERATED}
  DEPENDS tools/gen_fonts.py ${PF_I18N}/en.json ${PF_I18N}/it.json ${PF_FONT_FILES}
  VERBATIM)

file(GLOB PF_SOURCES CONFIGURE_DEPENDS src/*.cpp src/ui/*.cpp src/app/*.cpp)
add_library(photoframe_core STATIC ${PF_SOURCES} third_party/qrcodegen/qrcodegen.c ${PF_GENERATED}/pf_strings.cpp
            ${PF_GENERATED}/pf_fonts.cpp)
target_include_directories(photoframe_core PUBLIC include ${PF_GENERATED} PRIVATE src)
target_include_directories(photoframe_core SYSTEM PRIVATE third_party)

if(PROJECT_IS_TOP_LEVEL OR PF_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
