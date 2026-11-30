cmake_minimum_required(VERSION 3.16)
project(omp_dialog_guard VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OMP_DIALOG_GUARD_BUILD_TESTS "Build the portable core tests" ON)
option(OMP_DIALOG_GUARD_BUILD_OPENMP "Build the open.mp component" ON)
option(OMP_DIALOG_GUARD_BUILD_LOAD_TEST "Build the dlopen ABI smoke test" ON)

set(OMP_DIALOG_GUARD_SDK "" CACHE PATH
    "open.mp SDK root (contains include/sdk.hpp and include/Server/)")
# Parent of pawn-natives/ and pawnc/source used by pawn-natives / amx headers.
set(OMP_DIALOG_GUARD_PAWN_ROOT "/home/boxd/.hermes/cache/scratch" CACHE PATH
    "Directory containing pawn-natives/ and pawnc/source")

# --- Portable core: no server SDK ------------------------------------------
add_library(dialog_guard_core STATIC src/core/guard.cpp)
target_include_directories(dialog_guard_core PUBLIC include)
target_compile_options(dialog_guard_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)

if(OMP_DIALOG_GUARD_BUILD_TESTS)
  enable_testing()
  add_executable(dialog_guard_tests tests/main.cpp)
  target_link_libraries(dialog_guard_tests PRIVATE dialog_guard_core)
  add_test(NAME dialog_guard_core_tests COMMAND dialog_guard_tests)
endif()

# --- open.mp component -----------------------------------------------------
if(OMP_DIALOG_GUARD_BUILD_OPENMP)
  if(NOT OMP_DIALOG_GUARD_SDK)
    message(FATAL_ERROR "OMP_DIALOG_GUARD_BUILD_OPENMP requires -DOMP_DIALOG_GUARD_SDK=<path>")
  endif()

  add_library(dialog_guard_openmp SHARED platforms/openmp/guard.cpp)
  target_link_libraries(dialog_guard_openmp PRIVATE dialog_guard_core)
  target_include_directories(dialog_guard_openmp SYSTEM PRIVATE
    ${OMP_DIALOG_GUARD_SDK}/include
    ${OMP_DIALOG_GUARD_SDK}/lib/glm
    ${OMP_DIALOG_GUARD_SDK}/lib/robin-hood-hashing/src/include
    ${OMP_DIALOG_GUARD_SDK}/lib/span-lite/include
    ${OMP_DIALOG_GUARD_SDK}/lib/string-view-lite/include
    ${OMP_DIALOG_GUARD_PAWN_ROOT}
    ${OMP_DIALOG_GUARD_PAWN_ROOT}/pawnc/source
    ${OMP_DIALOG_GUARD_PAWN_ROOT}/pawnc/source/linux
  )
  set_target_properties(dialog_guard_openmp PROPERTIES
    PREFIX ""
    OUTPUT_NAME "DialogGuard"
  )

  # --- dlopen ABI smoke test ----------------------------------------------
  # The source is generated here so the repository keeps only the two
  # adapter/build files; it does the same thing open.mp does at startup.
  if(OMP_DIALOG_GUARD_BUILD_LOAD_TEST)
    set(LOAD_TEST_SRC ${CMAKE_CURRENT_BINARY_DIR}/load_component_test.cpp)
    file(WRITE ${LOAD_TEST_SRC} [=[
// Loads the component the way open.mp does and prints its identity.
#include <dlfcn.h>
#include <cstdio>

#include <sdk.hpp>

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "";
  void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    std::printf("dlopen failed: %s\n", dlerror());
    return 1;
  }

  using EntryPoint = IComponent* (*)();
  auto entry = reinterpret_cast<EntryPoint>(dlsym(handle, "ComponentEntryPoint"));
  if (!entry) {
    std::printf("ComponentEntryPoint not exported: %s\n", dlerror());
    return 1;
  }

  IComponent* component = entry();
  if (!component) {
    std::printf("entry point returned null\n");
    return 1;
  }

  const StringView name = component->componentName();
  const SemanticVersion version = component->componentVersion();
  std::printf("name=%.*s version=%d.%d.%d uid=0x%016llx\n",
              static_cast<int>(name.length()), name.data(), version.major, version.minor,
              version.patch, static_cast<unsigned long long>(component->getUID()));

  component->free();
  dlclose(handle);
  return 0;
}
]=])
    add_executable(dialog_guard_load_test ${LOAD_TEST_SRC})
    target_include_directories(dialog_guard_load_test SYSTEM PRIVATE
      ${OMP_DIALOG_GUARD_SDK}/include
      ${OMP_DIALOG_GUARD_SDK}/lib/glm
      ${OMP_DIALOG_GUARD_SDK}/lib/robin-hood-hashing/src/include
      ${OMP_DIALOG_GUARD_SDK}/lib/span-lite/include
      ${OMP_DIALOG_GUARD_SDK}/lib/string-view-lite/include
    )
    target_link_libraries(dialog_guard_load_test PRIVATE ${CMAKE_DL_LIBS})
    add_dependencies(dialog_guard_load_test dialog_guard_openmp)
    if(OMP_DIALOG_GUARD_BUILD_TESTS)
      add_test(NAME dialog_guard_load COMMAND dialog_guard_load_test
               $<TARGET_FILE:dialog_guard_openmp>)
    endif()
  endif()
endif()
