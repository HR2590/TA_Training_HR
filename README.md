
# Week 11 Day 4 — Gateway Lab

## 1. Project Overview

The supplied C++ gateway is the frozen Week 10 reference, originally provided without merchant permission enforcement.

The purpose of this implementation is to extend the existing gateway with a data-driven merchant permission policy without modifying the ISO 8583 protocol or affecting existing functionality.

The `schema.sql` file includes the `merchant_permissions` table and its initial permission records.

All data used in this lab is synthetic.

## 2. Implementation

The existing transaction decision function was extended to validate merchant permissions before forwarding eligible transactions to the authorizer.

The implementation follows these requirements:

- Merchant registration is validated before transaction permissions.
- Permission validation applies only to MTI `0100` and `0200`.
- The transaction type is identified using the MTI and the first two characters of DE3.
- DE42 identifies the merchant.
- SQLite is the source of truth for merchant permissions.
- SQL queries use prepared statements and bound parameters.
- Merchant identifiers and permissions are not hardcoded in the gateway.
- Permission changes do not require a gateway restart or rebuild.
- Existing transaction validation and persistence logic is preserved.
- Advice, reversal, and network management messages are not subject to the new permission policy.

### Transaction Type Identification

The transaction type is constructed using:

    Transaction Type = MTI + DE3 first two characters

| MTI | DE3 | Transaction Type | Description |
| --- | --- | --- | --- |
| 0200 | 000000 | 020000 | Purchase |
| 0200 | 4F0000 | 02004F | Purchase with additional data |
| 0200 | 200000 | 020020 | Refund |
| 0100 | 600000 | 010060 | Preauthorization |
| 0100 | 310000 | 010031 | Balance inquiry |

### Merchant Permission Query

The gateway validates the merchant permission using a parameterized SQL query:

```sql
SELECT 1
FROM merchant_permissions
WHERE merchant_ref = :merchant
AND transaction_type = :t_type
LIMIT 1;
```

The gateway reads merchant permissions but does not create, update, or delete permission records.

### Response Codes

| DE39 | Description |
| --- | --- |
| 00 | Approved by the synthetic authorizer |
| 03 | Merchant not registered |
| 14 | Invalid card number |
| 30 | Format error |
| 58 | Transaction not permitted for the merchant |
| 61 | Amount limit exceeded |
| 96 | Technical or database error |

Allowed transactions are forwarded to the authorizer for authorization.

Transactions rejected locally are not forwarded to the authorizer.

## 3. Transaction Decision Flow

```mermaid
flowchart TD
    A[Receive ISO 8583 message] --> B[Parse message]
    B --> C{MTI 0100 or 0200?}

    C -- No --> H[Existing message handling]
    C -- Yes --> D[Existing transaction validations]

    D --> E{Valid transaction?}
    E -- No --> R[Local decline]

    E -- Yes --> F{Merchant registered?}
    F -- No --> R03[Local decline DE39 = 03]

    F -- Yes --> G{Merchant permission exists?}
    G -- No --> R58[Local decline DE39 = 58]
    G -- Yes --> I[Forward to authorizer]

    F -- Database error --> R96[Local decline DE39 = 96]
    G -- Database error --> R96

    I --> J[Receive authorizer response]
    J --> K[Existing persistence and response handling]

    R --> L[Return local response]
    R03 --> L
    R58 --> L
    R96 --> L
```

## 4. Build and Dependencies

### Requirements

- Linux
- C++17
- CMake
- Boost headers
- SQLite development headers
- Python 3
- SQLite CLI

On Ubuntu:

```sh
sudo apt-get install cmake g++ libboost-dev libsqlite3-dev python3 sqlite3
```

When running as root inside a Docker container, `sudo` is not required.

### Build the Gateway

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j2
```

### Execute Parser Unit Tests

```sh
ctest --test-dir build --output-on-failure
```

### Initialize the Database

```sh
python3 tools/init_database.py --db payments.sqlite
```

The resulting gateway executable is located at:

```text
./build/gateway
```

## 5. Manual Integration Environment

Open three terminals in the project directory.

### Terminal 1 — Synthetic Authorizer

```sh
python3 tools/lab_peer.py authorizer --port 8501
```

### Terminal 2 — Gateway

```sh
ISO8583_DB_PATH="$PWD/payments.sqlite" ./build/gateway 127.0.0.1:8500 127.0.0.1:8501
```

### Terminal 3 — Client

```sh
python3 tools/lab_peer.py client --mti 0200 --de3 000000 --merchant MERCHANT0000001
```

To view the available client options:

```sh
python3 tools/lab_peer.py client --help
```

The lab peer supports the fields required for the manual exercises. It is not a complete NIBSS simulator.

Unique STAN and RRN values should be used for independent requests.

Permission changes must be performed only in the disposable lab database, not through the gateway.

## 6. Automated Integration Testing

A Python integration test suite was developed to validate the existing gateway functionality and the new merchant permission implementation.

The test suite is located at:

```text
tests/test_integration_model.py
```

The test suite uses the real C++ gateway executable, a synthetic authorizer, and an isolated SQLite database.

### Test Architecture

```mermaid
flowchart LR
    A[Python Test Client] <-->|TCP / ISO 8583| B[C++ Gateway]
    B <-->|SQL Queries| C[(SQLite Test Database)]
    B <-->|TCP / ISO 8583| D[Mock Authorizer]
    A --> E[Test Evidence]
    D --> E
    C --> E
```

### Test Automation Responsibilities

The test suite automatically:

- Creates an isolated temporary database.
- Starts the synthetic authorizer.
- Starts the gateway executable.
- Selects available local TCP ports.
- Generates synthetic ISO 8583 messages.
- Assigns unique STAN and RRN values.
- Validates expected and actual response codes.
- Verifies response MTI and correlation fields.
- Verifies transaction forwarding.
- Checks that forwarded payloads are not modified.
- Queries transaction persistence.
- Tests dynamic permission changes.
- Generates logs and test reports.
- Stops the gateway and authorizer after execution.

The original lab database is not modified during automated testing.

### Test Design Techniques

| Technique | Application |
| --- | --- |
| Equivalence Partitioning | Registered and unregistered merchants |
| Boundary Value Analysis | Transaction amount limits |
| Decision Table Testing | Merchant transaction permissions |
| Positive Testing | Allowed transactions |
| Negative Testing | Invalid and prohibited transactions |
| Regression Testing | Existing gateway functionality |

### Test Execution Modes

The test suite supports two execution modes:

| Mode | Description |
| --- | --- |
| baseline | Executes regression tests against the original gateway |
| full | Executes regression, functional, and dynamic permission tests |

The baseline is used as a reference to identify possible regressions introduced by the implementation.

## 7. Baseline Build and Execution

The original gateway corresponds to commit `f8f5e04`.

The following commands can be used to build the original version separately.

Ensure that all current changes are committed or safely stored before switching commits.

```sh
git switch --detach f8f5e04

cmake -S . -B build_baseline -DCMAKE_BUILD_TYPE=Debug
cmake --build build_baseline -j2

git switch w11_dy04
```

Execute the baseline regression tests:

```sh
python3 tests/test_integration_model.py \
    --gateway ./build_baseline/gateway \
    --mode baseline
```

### Baseline Results

```text
PASS RT01 valid purchase
PASS RT02 unregistered merchant
PASS RT03 invalid Luhn
PASS RT04 below amount limit
PASS RT05 at amount limit
PASS RT06 above amount limit
PASS RT07 missing DE2
PASS RT08 financial advice
PASS RT09 reversal
PASS RT10 network management

baseline: 10/10 PASS; 0 FAIL
```

All ten regression tests passed against the original gateway.

## 8. Modified Gateway Test Execution

Build the modified gateway:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j2
```

Execute the complete integration test suite:

```sh
python3 tests/test_integration_model.py \
    --gateway ./build/gateway \
    --mode full
```

## 9. Regression Test Results

The regression tests verify that existing gateway functionality remains unchanged after the implementation.

| ID | Test Case | Expected DE39 | Actual DE39 | Forwarded | Baseline | Modified |
| --- | --- | --- | --- | --- | --- | --- |
| RT01 | Valid purchase | 00 | 00 | Yes | PASS | PASS |
| RT02 | Unregistered merchant | 03 | 03 | No | PASS | PASS |
| RT03 | Invalid Luhn | 14 | 14 | No | PASS | PASS |
| RT04 | Amount below limit | 00 | 00 | Yes | PASS | PASS |
| RT05 | Amount at limit | 61 | 61 | No | PASS | PASS |
| RT06 | Amount above limit | 61 | 61 | No | PASS | PASS |
| RT07 | Missing DE2 | 30 | 30 | No | PASS | PASS |
| RT08 | Financial advice | 00 | 00 | Yes | PASS | PASS |
| RT09 | Reversal | 00 | 00 | Yes | PASS | PASS |
| RT10 | Network management | 00 | 00 | Yes | PASS | PASS |

**Baseline result: 10/10 PASS**

**Modified gateway result: 10/10 PASS**

No regressions were identified within the executed scenarios.

## 10. Functional Permission Test Results

These tests verify the new merchant permission requirements.

| ID | Test Case | Transaction Type | Merchant | Expected DE39 | Actual DE39 | Forwarded | Status |
| --- | --- | --- | --- | --- | --- | --- | --- |
| FT01 | Purchase allowed | 020000 | 1 | 00 | 00 | Yes | PASS |
| FT02 | Purchase allowed | 020000 | 10 | 00 | 00 | Yes | PASS |
| FT03 | Additional data allowed | 02004F | 1 | 00 | 00 | Yes | PASS |
| FT04 | Additional data allowed | 02004F | 2 | 00 | 00 | Yes | PASS |
| FT05 | Additional data denied | 02004F | 3 | 58 | 58 | No | PASS |
| FT06 | Refund allowed | 020020 | 1 | 00 | 00 | Yes | PASS |
| FT07 | Refund denied | 020020 | 2 | 58 | 58 | No | PASS |
| FT08 | Preauthorization allowed | 010060 | 4 | 00 | 00 | Yes | PASS |
| FT09 | Preauthorization denied | 010060 | 3 | 58 | 58 | No | PASS |
| FT10 | Balance inquiry denied | 010031 | 1 | 58 | 58 | No | PASS |

**Result: 10/10 PASS**

All tested merchant permissions were correctly enforced.

Prohibited transactions were rejected locally with DE39 `58` and were not forwarded to the authorizer.

## 11. Dynamic Permission Test Results

These tests verify that merchant permission changes take effect while the gateway is running.

The test suite simulates an external administrative system by modifying permission records directly in the isolated SQLite database.

| ID | Test Case | Expected DE39 | Actual DE39 | Forwarded | Status |
| --- | --- | --- | --- | --- | --- |
| DP01 | Existing permission | 00 | 00 | Yes | PASS |
| DP02 | Removed permission | 58 | 58 | No | PASS |
| DP03 | Restored permission | 00 | 00 | Yes | PASS |
| DP04 | New permission granted | 00 | 00 | Yes | PASS |
| DP05 | New permission removed | 58 | 58 | No | PASS |

**Result: 5/5 PASS**

### Dynamic Permission Flow

```mermaid
flowchart TD
    A[Existing permission] --> B[Transaction approved - 00]
    B --> C[Remove permission from database]
    C --> D[Transaction declined - 58]
    D --> E[Restore permission]
    E --> F[
```


### 12. Test Execution Summary

| Test Group | Executed | Passed | Failed | Pass Rate |
| --- | ---: | ---: | ---: | ---: |
| Baseline Regression | 10 | 10 | 0 | 100% |
| Modified Regression | 10 | 10 | 0 | 100% |
| Functional Permissions | 10 | 10 | 0 | 100% |
| Dynamic Permissions | 5 | 5 | 0 | 100% |
| **Total Executions** | **35** | **35** | **0** | **100%** |

A total of 25 different integration test cases were designed.

The 10 regression tests were executed against both the original
and modified gateway, resulting in 35 successful test executions.

## 13. Technical Evidence

All generated technical evidence is included in the Git repository
under the `evidence/` directory.

The evidence is separated into two directories to distinguish
the original gateway results from the modified gateway results.

### Evidence Directory Structure

```text
evidence/
├── baseline/
│   ├── gateway.log
│   ├── authorizer.log
│   ├── results.json
│   ├── database_results.json
│   └── summary.txt
└── full/
    ├── gateway.log
    ├── authorizer.log
    ├── results.json
    ├── database_results.json
    └── summary.txt
```

### Baseline Evidence

| Evidence | File | Description |
| --- | --- | --- |
| Gateway logs | [gateway.log](evidence/baseline/gateway.log) | Original gateway processing and decisions |
| Authorizer logs | [authorizer.log](evidence/baseline/authorizer.log) | Transactions received by the authorizer |
| Test results | [results.json](evidence/baseline/results.json) | Expected and actual test results |
| Database results | [database_results.json](evidence/baseline/database_results.json) | Database query results |
| Test summary | [summary.txt](evidence/baseline/summary.txt) | Baseline execution summary |

### Modified Gateway Evidence

| Evidence | File | Description |
| --- | --- | --- |
| Gateway logs | [gateway.log](evidence/full/gateway.log) | Modified gateway processing and decisions |
| Authorizer logs | [authorizer.log](evidence/full/authorizer.log) | Transactions forwarded to the authorizer |
| Test results | [results.json](evidence/full/results.json) | Expected and actual test results |
| Database results | [database_results.json](evidence/full/database_results.json) | Transaction persistence and permission records |
| Test summary | [summary.txt](evidence/full/summary.txt) | Complete integration test summary |

### Gateway Logs

The automated test suite captures the standard output and
standard error of the C++ gateway.

The logs provide evidence of transaction processing,
local declines, response codes, and gateway behavior.

To inspect the modified gateway logs:

```sh
cat evidence/full/gateway.log
```

To identify transactions rejected by the merchant permission policy:

```sh
awk '/code=58/' evidence/full/gateway.log
```

### Authorizer Logs

The synthetic authorizer records the transactions it receives
from the gateway.

These logs provide evidence that permitted transactions are
forwarded and locally rejected transactions are not forwarded.

```sh
cat evidence/full/authorizer.log
```

For example, test case FT05 uses STAN `000015`.
This transaction is expected to be rejected locally with DE39 `58`.

```sh
awk '/STAN=000015/' evidence/full/authorizer.log
```

No matching record is expected in the authorizer log.

### Database Query Results

The automated test suite executes SQL queries against an isolated
SQLite database and exports the results to `database_results.json`.

The database evidence includes:

- Initial merchant permission records.
- Final merchant permission records.
- Persisted transaction records.
- STAN and RRN correlation values.
- Merchant references.
- Transaction operations.
- Transaction status.
- Transaction outcome codes.

The following query is used to inspect merchant permissions:

```sql
SELECT merchant_ref, transaction_type
FROM merchant_permissions
ORDER BY merchant_ref, transaction_type;
```

The following query is used to inspect transaction persistence:

```sql
SELECT
    stan,
    rrn,
    merchant_ref,
    operation,
    status,
    outcome_code
FROM transactions;
```

The exported database results can be inspected using:

```sh
python3 -m json.tool evidence/full/database_results.json
```

### Evidence Traceability

Each integration test uses unique STAN and RRN values within
its execution.

These values allow correlation between:

- Test requests and responses.
- Gateway logs.
- Authorizer logs.
- Database records.
- Automated test results.

The evidence files are included in the repository so the
instructor can review the results without executing the
test suite again.

All evidence contains synthetic laboratory data.

## 14. Defect Report

### Defect Summary

| Classification | Detected Defects |
| --- | ---: |
| Pre-existing defects | 0 |
| Introduced regressions | 0 |
| New functionality defects | 0 |
| **Total detected defects** | **0** |

### Pre-existing Defects

The original gateway was tested using the baseline executable
before evaluating the modified implementation.

All 10 baseline regression tests passed.

No pre-existing defects were identified within the executed
test scenarios.

### Introduced Regressions

The same 10 regression tests were executed against the
modified gateway.

All regression tests passed with the same expected response
codes and forwarding behavior.

No regressions were identified within the executed scenarios.

### New Functionality Defects

All 10 functional permission tests and all 5 dynamic
permission tests passed.

No defects were identified in the tested merchant permission
scenarios.

### Testing Limitations

The current test suite does not provide exhaustive coverage.

The following scenarios remain outside the executed
integration test coverage:

- SQLite technical failure scenarios.
- Exhaustive merchant and transaction type combinations.
- Performance and stress testing.
- High-concurrency transaction processing.

No detected defects does not guarantee that the software
is completely free of defects.

## 15. Conclusion

The merchant permission policy was successfully integrated
into the existing C++ gateway.

The implementation uses SQLite as the source of truth
for merchant transaction permissions.

The executed integration tests demonstrate that:

- Permitted transactions are forwarded to the authorizer.
- Prohibited transactions are rejected locally with DE39 `58`.
- Existing merchant registration validation is preserved.
- Existing transaction validation remains functional.
- Permission changes take effect without restarting
  or rebuilding the gateway.
- Advice, reversal, and network management messages
  retain their tested behavior.

The original gateway passed all 10 baseline regression tests.

The modified gateway passed all 25 integration tests.

No defects or regressions were identified within the
executed test scenarios.

All technical evidence, including gateway logs, authorizer
logs, database query results, and automated test reports,
is included in the Git repository.

## 16. Repository Contents

The repository includes:

- C++ source code.
- C++ header files.
- CMake build configuration.
- SQLite schema.
- Database initialization tools.
- Synthetic authorizer and client tools.
- Automated integration test suite.
- Technical evidence and logs.
- README documentation and defect report.

Compiled executables, build directories, and temporary
SQLite databases are excluded from the submission.

The inherited `tests/test_gateway_integration.py` and
`tests/public/test_persistence.py` are historical exercises
from earlier gateway revisions and are not the acceptance
suite for this assignment.

