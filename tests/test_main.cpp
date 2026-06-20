#include "test_harness.hpp"

void run_layout_tests();
void run_id_tests();
void run_data_tests();
void run_input_tests();
void run_ui_tests();
void run_text_tests();

int main() {
    run_layout_tests();
    run_id_tests();
    run_data_tests();
    run_input_tests();
    run_ui_tests();
    run_text_tests();
    return test::failures == 0 ? 0 : 1;
}
