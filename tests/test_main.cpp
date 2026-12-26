#include <iostream>

void test_packet();
void test_lsdb();
void test_spf();

int main() {
    std::cout << "Running ospfd unit tests...\n";
    test_packet();
    test_lsdb();
    test_spf();
    std::cout << "All tests passed.\n";
    return 0;
}
