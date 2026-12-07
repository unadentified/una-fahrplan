#ifndef TEST_HARNESS_HPP
#define TEST_HARNESS_HPP

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

static int g_testPassed = 0;
static int g_testFailed = 0;

#define TEST(suite, name)                                                \
    static void test_##suite##_##name();                                 \
    struct TestReg_##suite##_##name                                      \
    {                                                                    \
        TestReg_##suite##_##name()                                       \
        {                                                                \
            fprintf(stderr, "  TEST  %s::%s\n", #suite, #name);         \
            test_##suite##_##name();                                     \
        }                                                                \
    } g_reg_##suite##_##name;                                            \
    static void test_##suite##_##name()

#define EXPECT_EQ(a, b)                                                  \
    do {                                                                 \
        auto _a = (a);                                                   \
        auto _b = (b);                                                   \
        if (_a != _b)                                                    \
        {                                                                \
            g_testFailed++;                                              \
            fprintf(stderr, "    FAIL %s:%d: EXPECT_EQ(%s, %s)\n",       \
                    __FILE__, __LINE__, #a, #b);                         \
            fprintf(stderr, "      got %lld, expected %lld\n",           \
                    (long long)_a, (long long)_b);                       \
            return;                                                      \
        }                                                                \
        g_testPassed++;                                                  \
    } while (0)

#define EXPECT_TRUE(expr)                                                \
    do {                                                                 \
        if (!(expr))                                                     \
        {                                                                \
            g_testFailed++;                                              \
            fprintf(stderr, "    FAIL %s:%d: EXPECT_TRUE(%s)\n",          \
                    __FILE__, __LINE__, #expr);                          \
            return;                                                      \
        }                                                                \
        g_testPassed++;                                                  \
    } while (0)

// For strings. EXPECT_EQ compares pointers, which silently passes for two different
// literals with the same text and fails for the same string in two buffers - so
// C-string assertions get their own macro rather than a cast.
#define EXPECT_STR_EQ(a, b)                                              \
    do {                                                                 \
        const char* _a = (a);                                            \
        const char* _b = (b);                                            \
        if (std::strcmp(_a, _b) != 0)                                    \
        {                                                                \
            g_testFailed++;                                              \
            fprintf(stderr, "    FAIL %s:%d: EXPECT_STR_EQ(%s, %s)\n",   \
                    __FILE__, __LINE__, #a, #b);                         \
            fprintf(stderr, "      got \"%s\", expected \"%s\"\n", _a, _b); \
            return;                                                      \
        }                                                                \
        g_testPassed++;                                                  \
    } while (0)

static int test_harness_run()
{
    int total = g_testPassed + g_testFailed;
    fprintf(stderr, "\nResults: %d passed, %d failed, %d total\n",
            g_testPassed, g_testFailed, total);
    return g_testFailed > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}

int main()
{
    return test_harness_run();
}

#endif
