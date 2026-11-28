#pragma once

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <vector>

std::vector<std::pair<const char*, std::function<void()>>>& TestRegistry();

struct TestRegistrar {
  TestRegistrar(const char* name, void (*fn)()) {
    TestRegistry().emplace_back(name, fn);
  }
};

#define TRAYNEST_TEST(name)                                        \
  void Test_##name();                                              \
  static TestRegistrar reg_##name(#name, Test_##name);            \
  void Test_##name()

#define TRAYNEST_ASSERT(cond)                                      \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::fprintf(stderr, "ASSERT failed: %s (%s:%d)\n",          \
                   #cond, __FILE__, __LINE__);                     \
      throw std::runtime_error("assert");                          \
    }                                                              \
  } while (0)