// Possessive names (ticket 2.11): "Granny's", but "Dennis'".

#include <unity.h>

#include "app/Names.h"

using fvb::possessive;

void setUp() {}
void tearDown() {}

void test_most_names_get_apostrophe_s() {
    TEST_ASSERT_EQUAL_STRING("Granny's", possessive("Granny").c_str());
    TEST_ASSERT_EQUAL_STRING("Sam's", possessive("Sam").c_str());  // an s at the start doesn't count
    TEST_ASSERT_EQUAL_STRING("Tío Javier's", possessive("Tío Javier").c_str());
    TEST_ASSERT_EQUAL_STRING("Pat Example (@patexample)'s", possessive("Pat Example (@patexample)").c_str());
}

void test_names_ending_in_s_get_just_an_apostrophe() {
    TEST_ASSERT_EQUAL_STRING("Dennis'", possessive("Dennis").c_str());
    TEST_ASSERT_EQUAL_STRING("JAMES'", possessive("JAMES").c_str());
    TEST_ASSERT_EQUAL_STRING("Uncle Chris'", possessive("Uncle Chris").c_str());
    TEST_ASSERT_EQUAL_STRING("Grandparents'", possessive("Grandparents").c_str());
}

void test_empty_name() { TEST_ASSERT_EQUAL_STRING("'s", possessive("").c_str()); }

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_most_names_get_apostrophe_s);
    RUN_TEST(test_names_ending_in_s_get_just_an_apostrophe);
    RUN_TEST(test_empty_name);
    return UNITY_END();
}
