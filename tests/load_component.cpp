// ABI smoke test: loads build/DialogGuard.so the way open.mp does and reads the
// component identity, so a broken entry point fails here instead of on a server.
#include <dlfcn.h>
#include <cstdio>

#include <sdk.hpp>

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "build/DialogGuard.so";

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
  std::printf("name=%.*s version=%d.%d.%d uid=%llu supported=%d\n",
              static_cast<int>(name.length()), name.data(), version.major, version.minor,
              version.patch, static_cast<unsigned long long>(component->getUID()),
              component->supportedVersion());

  component->free();
  dlclose(handle);
  return 0;
}
