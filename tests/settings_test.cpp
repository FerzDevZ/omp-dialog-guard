// Standalone checks for the shared guard.ini parser (include/guard/settings.hpp).
// No test framework: the CHECK macro records failures and the process exits
// non-zero when any check fails.
#include <cstdio>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "guard/settings.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

void Report(bool ok, const char* expr, const char* file, int line) {
  ++g_checks;
  if (ok) return;
  ++g_failures;
  std::printf("FAIL %s:%d: %s\n", file, line, expr);
}

#define CHECK(cond) Report((cond), #cond, __FILE__, __LINE__)

bool StartsWith(const std::string& text, const std::string& prefix) {
  return text.rfind(prefix, 0) == 0;
}

bool Contains(const std::string& text, const std::string& needle) {
  return text.find(needle) != std::string::npos;
}

// Writes a temporary ini next to the test binary and removes it on scope exit.
class TempFile {
 public:
  TempFile(std::string name, const std::string& body) : path_(std::move(name)) {
    std::ofstream out(path_, std::ios::binary | std::ios::trunc);
    out << body;
  }

  ~TempFile() { std::remove(path_.c_str()); }

  TempFile(const TempFile&) = delete;
  TempFile& operator=(const TempFile&) = delete;

  const std::string& path() const { return path_; }

 private:
  std::string path_;
};

void TestDefaultsWhenMissing() {
  const std::string path = "settings_test_missing.ini";
  std::remove(path.c_str());

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(path, &errors);

  CHECK(settings.max_age_ms == 300000.0);
  CHECK(settings.allow_unknown == true);
  CHECK(settings.reject_limit == 5);
  CHECK(settings.kick_on_reject == false);
  CHECK(settings.log_rejects == true);
  CHECK(errors.empty());
}

void TestOverrides() {
  TempFile file("settings_test_overrides.ini",
                "# hash comment\n"
                "; semicolon comment\n"
                "\n"
                "[guard]\n"
                "max_age_ms = 1500.5\n"
                "allow_unknown = 0\n"
                "reject_limit = 9\n"
                "on_reject = kick\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.empty());
  CHECK(settings.max_age_ms == 1500.5);
  CHECK(settings.allow_unknown == false);
  CHECK(settings.reject_limit == 9);
  CHECK(settings.kick_on_reject == true);
  CHECK(settings.log_rejects == true);
}

void TestOnRejectLogClearsKick() {
  TempFile file("settings_test_on_reject_log.ini",
                "[guard]\n"
                "on_reject = log\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.empty());
  CHECK(settings.kick_on_reject == false);
  CHECK(settings.log_rejects == true);
}

void TestOnRejectBadValue() {
  TempFile file("settings_test_on_reject_bad.ini",
                "[guard]\n"
                "on_reject = ban\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.size() == std::size_t{1});
  CHECK(!errors.empty() && StartsWith(errors[0], "line 2: "));
  CHECK(!errors.empty() && Contains(errors[0], "on_reject"));
  CHECK(settings.kick_on_reject == false);
}

void TestUnknownKey() {
  TempFile file("settings_test_unknown.ini",
                "[guard]\n"
                "colour = red\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  // Exactly one error, prefixed with the line number, naming the key.
  CHECK(errors.size() == std::size_t{1});
  CHECK(!errors.empty() && StartsWith(errors[0], "line 2: "));
  CHECK(!errors.empty() && Contains(errors[0], "colour"));
  CHECK(settings.allow_unknown == true);
}

void TestBadNumberKeepsDefault() {
  TempFile file("settings_test_bad_number.ini",
                "[guard]\n"
                "max_age_ms = fast\n"
                "reject_limit = 5x\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.size() == std::size_t{2});
  CHECK(!errors.empty() && StartsWith(errors[0], "line 2: "));
  CHECK(errors.size() > 1 && StartsWith(errors[1], "line 3: "));
  CHECK(settings.max_age_ms == 300000.0);
  CHECK(settings.reject_limit == 5);
}

void TestOtherSectionsIgnored() {
  TempFile file("settings_test_other_section.ini",
                "max_age_ms = 1\n"
                "[core]\n"
                "max_age_ms = 1\n"
                "allow_unknown = 0\n"
                "reject_limit = 2\n"
                "on_reject = kick\n"
                "[guard]\n"
                "reject_limit = 7\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.empty());
  CHECK(settings.max_age_ms == 300000.0);
  CHECK(settings.allow_unknown == true);
  CHECK(settings.kick_on_reject == false);
  CHECK(settings.reject_limit == 7);
}

void TestNegativeValuesRejected() {
  TempFile file("settings_test_negative.ini",
                "[guard]\n"
                "reject_limit = -3\n"
                "max_age_ms = -1\n");

  std::vector<std::string> errors;
  const guard::Settings settings = guard::LoadSettings(file.path(), &errors);

  CHECK(errors.size() == std::size_t{2});
  CHECK(settings.reject_limit == 5);
  CHECK(settings.max_age_ms == 300000.0);
}

}  // namespace

int main() {
  TestDefaultsWhenMissing();
  TestOverrides();
  TestOnRejectLogClearsKick();
  TestOnRejectBadValue();
  TestUnknownKey();
  TestBadNumberKeepsDefault();
  TestOtherSectionsIgnored();
  TestNegativeValuesRejected();

  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
