// nhllegacy - the HUT server's host-only tests: a few assert macros, no framework.
//
//   TEST(name) { CHECK(x == 1); CHECK_EQ(a, b); CHECK_TRUE(ok, "message"); }
//
// A failed check prints the file, line and both values, and the test goes on. The exe's exit
// code is the number of failed checks, capped at 100 (main.cpp).

#pragma once

#include <cstdint>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace hut_test {

struct Case {
  const char* name;
  void (*fn)();
};

std::vector<Case>& Registry();
struct Registrar {
  Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

void CountCheck();
void Fail(const char* file, int line, const std::string& what);
int Failures();
int Checks();

std::string Hex(const std::vector<std::uint8_t>& bytes);
std::vector<std::uint8_t> FromHex(const std::string& text);  // "0a ff", "0aff"; spaces ignored

template <class T>
std::string Show(const T& v) {
  if constexpr (std::is_same_v<T, std::vector<std::uint8_t>>) {
    return "hex " + Hex(v);
  } else if constexpr (std::is_same_v<T, std::string>) {
    return "\"" + v + "\"";
  } else if constexpr (std::is_enum_v<T>) {
    return std::to_string(static_cast<long long>(v));
  } else if constexpr (std::is_integral_v<T>) {
    return std::to_string(v);
  } else {
    std::ostringstream s;
    s << v;
    return s.str();
  }
}

}  // namespace hut_test

#define TEST(name)                                       \
  static void name();                                    \
  static hut_test::Registrar registrar_##name(#name, name); \
  static void name()

#define CHECK(cond)                                                          \
  do {                                                                       \
    hut_test::CountCheck();                                                  \
    if (!(cond)) hut_test::Fail(__FILE__, __LINE__, "CHECK failed: " #cond); \
  } while (0)

#define CHECK_MSG(cond, message)                                                          \
  do {                                                                                    \
    hut_test::CountCheck();                                                               \
    if (!(cond)) hut_test::Fail(__FILE__, __LINE__, std::string("CHECK failed: " #cond ": ") + (message)); \
  } while (0)

#define CHECK_EQ(a, b)                                                                              \
  do {                                                                                              \
    hut_test::CountCheck();                                                                         \
    const auto& check_a = (a);                                                                      \
    const auto& check_b = (b);                                                                      \
    if (!(check_a == check_b))                                                                      \
      hut_test::Fail(__FILE__, __LINE__,                                                            \
                     std::string("CHECK_EQ failed: " #a " == " #b "\n    left:  ") +                \
                         hut_test::Show(check_a) + "\n    right: " + hut_test::Show(check_b));      \
  } while (0)
