# FC 27 Amaral — parte nativa. Tudo escrito para este projeto, exceto o nximport (do BOTW do Amaral, MIT) e o mbedTLS (Apache-2.0).
#   nximport  : leitura de NSP/NCA/RomFS com as chaves do usuário
#   fc27core  : módulos do Switch, identificação, preparação transacional e a recompilação AOT (.fx)
#   fc27rt    : o runtime que executa os .fx nativos no ARM64 (kernel do Horizon em alto nível, IPC, serviços) — só aarch64
# Saídas:
#   Android (FC27_APP=ON): libfc27.so com a JNI do app (arm64-v8a, páginas de 16 KB)
#   senão: a ferramenta fc27 (identify/prepare/recomp/install-test/run) e os testes
cmake_minimum_required(VERSION 3.22)
project(fc27 C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
option(FC27_APP "biblioteca JNI do app Android" OFF)
option(FC27_SANITIZE "AddressSanitizer + UBSan (host)" OFF)
find_package(Threads REQUIRED)

if(ANDROID AND NOT FC27_APP)
  add_link_options(-static)   # ferramentas e testes estáticos: rodam por adb shell ou qemu-aarch64 sem o resto do Android
endif()
if(FC27_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_subdirectory(nximport)

add_library(fc27core STATIC
  fc27core/src/builds.c fc27core/src/lz4.c fc27core/src/modules.c fc27core/src/recomp.c fc27core/src/install.c fc27core/src/diag.c
  fc27core/src/ident.cpp fc27core/src/prepare.cpp)
target_include_directories(fc27core PUBLIC fc27core/include PRIVATE fc27core/src)
target_compile_definitions(fc27core PRIVATE _GNU_SOURCE _FILE_OFFSET_BITS=64)
target_compile_options(fc27core PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(fc27core PUBLIC nximport)

set(FC27_HAVE_RT OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
  set(FC27_HAVE_RT ON)
  add_library(fc27rt STATIC
    rt/src/boot.c rt/src/fx.c rt/src/ipc.c rt/src/kern.c rt/src/log.c rt/src/mem.c rt/src/services.c rt/src/svc.c rt/src/trap.c
    rt/src/entry.S)
  target_include_directories(fc27rt PUBLIC rt/include PRIVATE rt/src)
  target_compile_definitions(fc27rt PRIVATE _GNU_SOURCE _FILE_OFFSET_BITS=64)
  target_compile_options(fc27rt PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wno-unused-parameter>)
  target_link_libraries(fc27rt PUBLIC fc27core Threads::Threads)
  if(FC27_APP)
    target_compile_definitions(fc27rt PRIVATE FC27_LOGCAT)
    target_link_libraries(fc27rt PUBLIC log)
  endif()
endif()

if(FC27_APP)
  if(NOT FC27_HAVE_RT)
    message(FATAL_ERROR "a biblioteca do app é só arm64-v8a")
  endif()
  add_library(fc27 SHARED app/jni.c)
  target_compile_definitions(fc27 PRIVATE _GNU_SOURCE)
  target_compile_options(fc27 PRIVATE -Wall -Wextra -Wno-unused-parameter -fvisibility=hidden)
  target_link_options(fc27 PRIVATE -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,--exclude-libs,ALL)
  target_link_libraries(fc27 PRIVATE fc27rt fc27core android log)
else()
  add_executable(fc27cli tools/fc27cli.c)
  set_target_properties(fc27cli PROPERTIES OUTPUT_NAME fc27)
  target_compile_options(fc27cli PRIVATE -Wall -Wextra)
  if(FC27_HAVE_RT)
    target_compile_definitions(fc27cli PRIVATE FC27_HAVE_RT)
    target_link_libraries(fc27cli PRIVATE fc27rt)
  endif()
  target_link_libraries(fc27cli PRIVATE fc27core)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    enable_testing()
    add_subdirectory(tests)
  endif()
endif()
