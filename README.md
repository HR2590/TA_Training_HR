# W11D3 — Payment Gateway: When the Specification Changes

## Project Overview

This project extends the existing C++ ISO 8583 payment gateway
to implement the RB-01 card expiration validation requirement.

The objective is to introduce a new mandatory business rule
while preserving the existing behavior of transactions outside
the scope of the change.

RB-01 is a fictional acquiring bank requirement created for
this training assignment. It does not modify the NIBSS POS
ISO 8583 Interface Specification v1.16.

## 1. Project Structure

```text
.
├── include/
│   ├── database.hpp
│   ├── gateway.hpp
│   ├── iso8583_parser.hpp
│   ├── logger.hpp
│   ├── rb01.hpp
│   └── session.hpp
├── src/
│   ├── database.cpp
│   ├── gateway.cpp
│   ├── iso8583_parser.cpp
│   ├── logger.cpp
│   ├── main.cpp
│   ├── rb01.cpp
│   └── session.cpp
├── tests/
│   └── test_rb01.cpp
├── tools/
│   └── init_database.py
├── CMakeLists.txt
├── .gitignore
└── README.md
```

## 2. Requirements and Dependencies

The project is designed to run in a Linux or WSL environment.

Required dependencies:

- C++17-compatible compiler
- CMake
- Boost headers
- SQLite3 development libraries
- Python 3
- Git
- POSIX threads

For Ubuntu or Debian-based environments, install the
dependencies using:

```bash
sudo apt update
sudo apt install -y build-essential cmake libboost-all-dev \
    libsqlite3-dev sqlite3 python3 git
```

If the provided classroom Docker environment already contains
these dependencies, this installation step is not required.

## 3. Clone the Repository

### Repository Clone URL

https://github.com/HR2590/TA_Training_HR.git

### Feature Branch URL

https://github.com/HR2590/TA_Training_HR/tree/feature/rb01-expiration

### Clone Instructions

```bash
git clone -b feature/rb01-expiration https://github.com/HR2590/TA_Training_HR.git
cd TA_Training_HR
```

### Git Information

- Original branch: `w11_dy03`
- Feature branch: `feature/rb01-expiration`
- Baseline tag: `baseline`
- Baseline commit: `5945397`

## 4. Baseline

The original gateway implementation is preserved in Git
using the `baseline` tag.

- Baseline tag: `baseline`
- Baseline commit: `5945397`

### Original Build Commands

```bash
cmake -S . -B build -DBUILD_TESTING=OFF
cmake --build build -j2
```

These commands were intended for building the original
baseline before implementing RB-01.

Testing was disabled because the original test target
references unavailable test source files.

The baseline provides traceability between the original
implementation and the RB-01 specification change.

## 5. Build the Updated Gateway

From the root directory of the updated project, configure
and compile the gateway with unit testing enabled:

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j2
```

The generated executables are:

| Executable | Description |
|------------|-------------|
| `build/gateway` | ISO 8583 payment gateway |
| `build/test_rb01` | RB-01 automated unit tests |

To compile without unit tests:

```bash
cmake -S . -B build -DBUILD_TESTING=OFF
cmake --build build -j2
```

## 6. Initialize the Database

Create the SQLite database using the existing initialization
script:

```bash
python3 tools/init_database.py --db gateway.sqlite
```

The existing database schema remains unchanged.

The generated database is a local runtime artifact and
should not be committed to Git.

## 7. Run the Gateway

Start the existing classroom authorizer on the configured
upstream address before sending transaction traffic.

Run the gateway using:

```bash
ISO8583_DB_PATH="$PWD/gateway.sqlite" \
./build/gateway 127.0.0.1:8500 127.0.0.1:8501
```

### Command-line Arguments

```text
./build/gateway <listen_ip:port> <authorizer_ip:port>
```

| Argument | Value | Description |
|----------|-------|-------------|
| Listen endpoint | `127.0.0.1:8500` | Incoming client connections |
| Authorizer endpoint | `127.0.0.1:8501` | Upstream authorizer |
| ISO8583_DB_PATH | `gateway.sqlite` | SQLite database location |

The gateway preserves the existing two-byte length-prefixed
ISO 8583 TCP interface.

## 8. RB-01 Business Requirement

### Applicability

RB-01 applies to client-originated transaction requests
that contain DE14, regardless of the processing code (DE3)
or the specific MTI within the applicable transaction scope.

The implementation evaluates message class and message
function to determine applicability.

The following messages are excluded:

- Responses
- Advice messages
- Reversal messages
- Network management messages
- Requests without DE14

Requests without DE14 retain their existing behavior,
including existing mandatory-field validations.

### Date Validation

The rule validates the following ISO 8583 data elements:

| Data Element | Format | Description |
|--------------|--------|-------------|
| DE13 | MMDD | Local transaction date |
| DE14 | YYMM | Card expiration date |
| DE39 | Two characters | Response code |

Validation requirements:

- DE13 must be present when RB-01 applies.
- DE13 must contain four numeric characters.
- DE13 must represent a valid calendar date.
- The transaction year is the UTC calendar year at
  gateway receipt.
- DE14 must contain four numeric characters.
- The expiration month must be between 01 and 12.
- Expiration years are interpreted as 2000–2099.
- A card remains valid through the last day of its
  expiration month.

The Boost Gregorian calendar library is used to validate
calendar dates, including leap years and month-specific
day limits.

### Rule Outcomes

| Result | Meaning | Gateway behavior |
|--------|---------|------------------|
| Empty string | Rule passed or is not applicable | Continue processing |
| `30` | Format error | Reject locally |
| `54` | Expired card | Reject locally |

Passing RB-01 does not represent transaction approval.

Existing gateway validations and upstream authorization
remain applicable.

## 9. Design and Architecture

The expiration validation logic is separated from the
existing session-processing logic.

### Modified Components

| Component | Responsibility |
|-----------|----------------|
| `rb01.hpp` | Declares the RB-01 validation interface |
| `rb01.cpp` | Implements applicability and date validation |
| `session.cpp` | Integrates RB-01 into the gateway flow |
| `CMakeLists.txt` | Configures the RB-01 library and test target |
| `test_rb01.cpp` | Implements automated unit tests |

### Processing Flow

```mermaid
flowchart TD
    A[Receive client message] --> B[Parse ISO 8583 message]
    B --> C{Decodable message?}
    C -->|No| D[Existing error handling]
    C -->|Yes| E{RB-01 applicable?}

    E -->|No| H[Existing gateway rules]
    E -->|Yes| F[Validate DE13 and DE14]

    F --> G{Expiration validation passed?}
    G -->|Yes| H
    G -->|No| I[Generate local response]

    H --> J{Existing rules passed?}
    J -->|No| I
    J -->|Yes| K[Forward to authorizer]

    K --> L[Receive authorizer response]
    L --> M[Return response to client]
    I --> M
```

RB-01 is evaluated before the existing local business rules.

When RB-01 returns a decline code, the gateway must generate
the corresponding local response and prevent the request
from reaching the authorizer.

### Scope Preservation

The following components and behaviors remain unchanged:

- NIBSS ISO 8583 field definitions.
- Database schema.
- Transport architecture.
- Upstream authorizer.
- Existing amount validation.
- Existing Luhn validation.
- Existing merchant validation.
- Existing handling of undecodable messages.
- Existing behavior of transactions outside RB-01 scope.

Unrelated baseline defects are outside the scope of this
implementation.

## 10. Automated Unit Tests

The RB-01 unit tests validate the business rule independently
from TCP connections, database operations and the authorizer.

Each test supplies an explicit receipt year, making the
results deterministic and independent of the execution date.

### Test Coverage

The test suite contains 34 test cases covering:

| Category | Coverage |
|----------|----------|
| Valid cards | Future expiration dates |
| Expired cards | Previous months and years |
| Boundary conditions | Same expiration month and last valid day |
| Calendar validation | Invalid months, days and leap years |
| Invalid DE13 | Missing, non-numeric and incorrect length |
| Invalid DE14 | Invalid month, non-numeric and incorrect length |
| Missing DE14 | Existing behavior preserved |
| Applicable messages | Authorization and financial requests |
| Exempt messages | Responses, advice, reversals and network management |

### Build and Execute All Tests

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j2
ctest --test-dir build -V
```

The `-V` option displays the individual test case results.

Alternatively, execute the test binary directly:

```bash
./build/test_rb01
```

### Execute an Individual Test

The test executable supports filtering by the exact test name.

```bash
./build/test_rb01 "Valid card"
```

Additional examples:

```bash
./build/test_rb01 "Expired month"
./build/test_rb01 "Same expiration month"
./build/test_rb01 "Missing DE13"
./build/test_rb01 "Both fields missing"
./build/test_rb01 "Reversal request exempt"
./build/test_rb01 "Network management exempt"
```

### Display Failed Tests Only

```bash
./build/test_rb01 2>&1 | grep "FAIL:"
```

### Rebuild and Execute Tests

```bash
cmake --build build -j2 && ctest --test-dir build -V
```

### Actual Test Results

A successful execution should produce:

```text
===== TEST SUMMARY =====
Total:  34
Passed: 34
Failed: 0
```

CTest reports one registered test executable, which
internally executes all 34 test cases.

The executable returns a non-zero exit code if any test
fails or if the requested test name does not exist.

The actual execution results are recorded in the assignment
worksheet.

The instructor-only acceptance tests are not included
in this repository.

## 11. Git History and Reproducibility

The original implementation is preserved using the
`baseline` tag.

To inspect the repository history:

```bash
git log --oneline --decorate --graph --all
```

To inspect the baseline commit:

```bash
git show baseline
```

To compare the RB-01 implementation against the baseline:

```bash
git diff baseline HEAD
```

To verify the current branch:

```bash
git branch --show-current
```

Generated build artifacts, local databases and editor-specific
configuration files are excluded from version control.

## 12. Repository Information

- Author: Homero Ulises Ramos Torres
- Assignment: W11D3 — When the Specification Changes
- Language: C++17
- Build system: CMake
- Database: SQLite3
- Calendar validation: Boost Gregorian
- Protocol: ISO 8583
- Protocol profile: NIBSS POS ISO 8583 v1.16
- Business requirement: RB-01



## 13. References

- NIBSS POS ISO 8583 Interface Specification v1.16 (2018).
- W11D3 Assignment: When the Specification Changes.
- Bank Technical Bulletin RB-01: Card Expiration Validation.

## 14. Disclaimer

This project is intended exclusively for educational and
training purposes.

RB-01 is a fictional bank requirement and is not part of
the published NIBSS specification.

Only synthetic card and transaction data must be used.