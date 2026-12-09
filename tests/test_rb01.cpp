#include "rb01.hpp"
#include <iostream>
#include <string>
#include <cstdlib>

using pm = payment_gateway::ParsedMessage;

void test_expiration(
    const std::string& name,
    const std::string& mti,
    const std::string& de13,
    const std::string& de14,
    int receipt_year,
    const std::string& expected,
    int& passed,
    int& failed,
    const std::string& filter)
{
    // Skip tests that do not match the filter
    if (!filter.empty() && name != filter)
        return;

    pm request{};

    request.mti = mti;

    request.present[13] = !de13.empty();
    request.fields[13] = de13;

    request.present[14] = !de14.empty();
    request.fields[14] = de14;

    const std::string result =
        rb01::check_expiration(request, receipt_year);

    if (result != expected)
    {
        std::cerr << "FAIL: " << name
                  << " Expected: [" << expected << "]"
                  << " Actual: [" << result << "]\n";

        ++failed;
    }
    else
    {
        std::cout << "PASS: " << name << '\n';

        ++passed;
    }
}

int main(int argc, char* argv[])
{
    int passed = 0;
    int failed = 0;

    // Optional test name from command line
    const std::string filter = argc > 1 ? argv[1] : "";

    // ==========================================
    // Positive Test Cases
    // ==========================================

    test_expiration("Valid card", "0100", "1209", "2701", 2026, "", passed, failed, filter);
    test_expiration("Same expiration month", "0100", "1209", "2612", 2026, "", passed, failed, filter);
    test_expiration("Last valid day", "0100", "1231", "2612", 2026, "", passed, failed, filter);
    test_expiration("Valid leap year", "0100", "0229", "2812", 2028, "", passed, failed, filter);

    // ==========================================
    // Negative Test Cases - Expired Card
    // ==========================================

    test_expiration("Expired month", "0100", "1201", "2611", 2026, "54", passed, failed, filter);
    test_expiration("Expired year", "0100", "0101", "2512", 2026, "54", passed, failed, filter);
    test_expiration("First day after expiration month", "0100", "0201", "2601", 2026, "54", passed, failed, filter);

    // ==========================================
    // Negative Test Cases - Invalid DE13
    // ==========================================

    test_expiration("Invalid month 13", "0100", "1301", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Invalid month 00", "0100", "0001", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Invalid day 32", "0100", "0132", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Invalid day 00", "0100", "0100", "2712", 2026, "30", passed, failed, filter);
    test_expiration("April 31", "0100", "0431", "2712", 2026, "30", passed, failed, filter);
    test_expiration("February 30", "0100", "0230", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Non-leap year", "0100", "0229", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Non-numeric DE13", "0100", "12AB", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Short DE13", "0100", "120", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Long DE13", "0100", "12091", "2712", 2026, "30", passed, failed, filter);
    test_expiration("Missing DE13", "0100", "", "2712", 2026, "30", passed, failed, filter);

    // ==========================================
    // Negative Test Cases - Invalid DE14
    // ==========================================

    test_expiration("Invalid expiration month 13", "0100", "1209", "2713", 2026, "30", passed, failed, filter);
    test_expiration("Invalid expiration month 00", "0100", "1209", "2700", 2026, "30", passed, failed, filter);
    test_expiration("Non-numeric DE14", "0100", "1209", "27AB", 2026, "30", passed, failed, filter);
    test_expiration("Short DE14", "0100", "1209", "271", 2026, "30", passed, failed, filter);
    test_expiration("Long DE14", "0100", "1209", "27121", 2026, "30", passed, failed, filter);

    // ==========================================
    // Applicability Test Cases
    // ==========================================

    test_expiration("Missing DE14", "0100", "1209", "", 2026, "", passed, failed, filter);
    test_expiration("Both fields missing", "0100", "", "", 2026, "", passed, failed, filter);

    test_expiration("Financial request expired", "0200", "1209", "2512", 2026, "54", passed, failed, filter);
    test_expiration("Financial request valid", "0200", "1209", "2712", 2026, "", passed, failed, filter);

    test_expiration("Authorization response exempt", "0110", "1209", "2512", 2026, "", passed, failed, filter);
    test_expiration("Financial response exempt", "0210", "1209", "2512", 2026, "", passed, failed, filter);

    test_expiration("Authorization advice exempt", "0120", "1209", "2512", 2026, "", passed, failed, filter);
    test_expiration("Financial advice exempt", "0220", "1209", "2512", 2026, "", passed, failed, filter);

    test_expiration("Reversal request exempt", "0400", "1209", "2512", 2026, "", passed, failed, filter);
    test_expiration("Reversal advice exempt", "0420", "1209", "2512", 2026, "", passed, failed, filter);

    test_expiration("Network management exempt", "0800", "1209", "2512", 2026, "", passed, failed, filter);

    // ==========================================
    // Validate Test Selection
    // ==========================================

    if (passed + failed == 0)
    {
        std::cerr << "No matching test cases found: "
                  << filter << '\n';

        return EXIT_FAILURE;
    }

    // ==========================================
    // Test Summary
    // ==========================================

    std::cout << "\n===== TEST SUMMARY =====\n";
    std::cout << "Total:  " << passed + failed << '\n';
    std::cout << "Passed: " << passed << '\n';
    std::cout << "Failed: " << failed << '\n';

    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}