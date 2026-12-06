# Day 5 public gateway tests

Run these tests from the package's `student/` directory.
The script reuses the Python standard-library network/SQLite fixture in
`day05_codec_only/tests/public/test_persistence.py`.

Build your gateway and run:

    python3 public_tests/test_day05_gateway.py \
      --gateway ./day05_codec_only/build/gateway

Run one scenario with `--case amount`, `--case luhn`, `--case merchant`,
`--case allowed`, `--case fragments`, `--case precedence`, `--case missing`,
or `--case bad_bitmap`.

The tests create temporary databases and loopback sockets. They do not
modify a student's existing transactions database.

## Questions - 25 points (5 points each)

### 1. Why can a gateway reject a request locally while an upstream authorization remains necessary for allowed requests?

The gateway can reject requests that fail predefined business rules, such as an invalid PAN, an amount exceeding the allowed limit, or an unregistered merchant. However, passing these checks does not mean the transaction is approved. The upstream authorizer must still make the authorization decision based on factors such as available funds, account status, and fraud controls.

### 2. Explain how backpressure differs from a transaction policy check.

Backpressure is a mechanism used to control the flow of incoming data when a system cannot process requests fast enough, preventing resource exhaustion. A transaction policy check evaluates whether a transaction complies with predefined business rules. Backpressure protects system resources, while policy checks enforce business requirements.

### 3. Why should policy evaluation return an explicit result and reason instead of mixing database writes into every rule?

Returning an explicit result and reason separates business logic from database persistence. This improves maintainability, testability, and reusability. It also allows the gateway to handle routing, logging, and database updates consistently without duplicating logic across individual rules.

### 4. What is the risk of treating an SQL lookup failure as “merchant not registered”?

An SQL lookup failure does not prove that a merchant is unregistered. Treating a database error as a business rejection could incorrectly decline valid transactions and hide technical problems. The gateway must distinguish between a business decline and a technical error to avoid incorrect outcomes and misleading records.

### 5. Why is a monotonic clock preferable to wall-clock time when measuring gateway latency?

A monotonic clock moves forward independently of system clock adjustments, such as NTP synchronization or manual time changes. Using `std::chrono::steady_clock` provides reliable elapsed-time measurements for gateway latency and timeouts, while wall-clock time is more appropriate for transaction timestamps and audit records.