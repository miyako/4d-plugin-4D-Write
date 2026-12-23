#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

std::vector<TestCase>& registry();
extern int gFailures;

struct TestRegistrar {
    TestRegistrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

#define TEST(name)                                                   \
    static void test_##name();                                       \
    static TestRegistrar registrar_##name(#name, test_##name);       \
    static void test_##name()

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::printf("  %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);   \
            ++gFailures;                                                             \
        }                                                                            \
    } while (0)

#define CHECK_EQ(a, b)                                                                                  \
    do {                                                                                                \
        auto va_ = (a);                                                                                 \
        auto vb_ = (b);                                                                                 \
        if (!(va_ == vb_)) {                                                                            \
            std::printf("  %s:%d: CHECK_EQ failed: %s != %s\n", __FILE__, __LINE__, #a, #b);           \
            ++gFailures;                                                                                \
        }                                                                                               \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                                \
    do {                                                                                                     \
        double va_ = (a), vb_ = (b);                                                                         \
        if (std::fabs(va_ - vb_) > (eps)) {                                                                  \
            std::printf("  %s:%d: CHECK_NEAR failed: %s=%g %s=%g\n", __FILE__, __LINE__, #a, va_, #b, vb_); \
            ++gFailures;                                                                                     \
        }                                                                                                    \
    } while (0)
