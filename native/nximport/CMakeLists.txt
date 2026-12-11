# nximport: NSP/XCI + chaves -> exefs + RomFS (lidos no lugar ou extraídos). Vindo do BOTW do Amaral
# (rickamaral94/Botwnspxci @ 1b5a894, tools/nximport, MIT © Peiikai), com o Title ID como parâmetro.
# Biblioteca estática usada pelo fc27core (importação/identificação) e pelo runtime (fsp-srv lê a RomFS dos NSPs).
cmake_minimum_required(VERSION 3.18)
if(NOT TARGET nximport)
project(nximport CXX C)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NXIMPORT_TOOLS "a CLI e os testes" OFF)

set(MBEDTLS ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/mbedtls)
if(NOT EXISTS ${MBEDTLS}/library/aes.c)
  message(FATAL_ERROR "third_party/mbedtls ausente: git submodule update --init third_party/mbedtls")
endif()
add_library(nximport_mbedtls STATIC
  ${MBEDTLS}/library/aes.c ${MBEDTLS}/library/aesce.c ${MBEDTLS}/library/aesni.c
  ${MBEDTLS}/library/sha256.c ${MBEDTLS}/library/platform_util.c)
target_include_directories(nximport_mbedtls PUBLIC ${MBEDTLS}/include ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${MBEDTLS}/library)
target_compile_definitions(nximport_mbedtls PUBLIC MBEDTLS_CONFIG_FILE="mbedtls_config.h")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(nximport_mbedtls PRIVATE -maes -mpclmul -msse2)
endif()

add_library(nximport STATIC
  src/io.cpp src/crypto.cpp src/keys.cpp src/container.cpp src/integrity.cpp src/nca.cpp src/romfs.cpp
  src/cnmt.cpp src/bktr.cpp src/compression.cpp src/nximport.cpp)
target_include_directories(nximport PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(nximport PUBLIC nximport_mbedtls Threads::Threads)
target_compile_options(nximport PRIVATE -Wall -Wextra)

if(NXIMPORT_TOOLS)
  add_executable(nximport_cli cli/main.cpp)
  set_target_properties(nximport_cli PROPERTIES OUTPUT_NAME nximport)
  target_link_libraries(nximport_cli nximport)
  add_executable(nximport_tests tests/test_main.cpp tests/synth.cpp tests/test_crypto.cpp tests/test_keys.cpp
                 tests/test_containers.cpp tests/test_import.cpp tests/test_corrupt.cpp tests/test_update.cpp tests/test_big.cpp
                 tests/test_compression.cpp)
  target_link_libraries(nximport_tests nximport)
endif()
endif()
