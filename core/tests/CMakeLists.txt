foreach(name engine golden pfr progressive png small label library settings state c_api flow ui web weather drive drive_photos)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE photoframe_core)
  target_compile_definitions(test_${name} PRIVATE TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                                                  REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../..")
  add_test(NAME ${name} COMMAND test_${name})
endforeach()

target_include_directories(test_small SYSTEM PRIVATE ../../cli/third_party/stb)

# The same engine with the square root of the Rust code: here the results must match bit for bit.
add_executable(test_engine_exact test_engine.cpp ../src/dither.cpp ../src/base.cpp ../src/panel.cpp ../src/frame.cpp
                                 ../src/render.cpp ../src/resample.cpp)
target_include_directories(test_engine_exact PRIVATE ../include)
target_compile_definitions(test_engine_exact PRIVATE PF_DITHER_SQRT TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME engine_exact COMMAND test_engine_exact)
