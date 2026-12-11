# fc27_tests: os testes do fc27core com pacotes sintéticos (gerador do nximport). No ARM64 também gera o pacote do teste de ponta a ponta.
add_executable(fc27_tests fc27_tests.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../nximport/tests/synth.cpp)
target_include_directories(fc27_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../nximport/tests ${CMAKE_CURRENT_SOURCE_DIR}/../fc27core/include)
target_compile_options(fc27_tests PRIVATE -Wall -Wno-unused-function)
target_link_libraries(fc27_tests PRIVATE fc27core)
add_test(NAME fc27_tests COMMAND fc27_tests)
