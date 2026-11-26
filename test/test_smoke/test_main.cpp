#include <unity.h>

void setUp() {}
void tearDown() {}

void test_native_harness_ready() {
    TEST_ASSERT_EQUAL_INT(100, 100);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_native_harness_ready);
    return UNITY_END();
}
