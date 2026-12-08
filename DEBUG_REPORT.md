# Week 11 — Day 1: Debugging Report

**Author:** Homero Ulises Ramos Torres  
**Language:** C++17  
**Debugging Tool:** GDB  
**Database:** SQLite  

## 1. Initial Symptom and Reproduction

The payment gateway correctly rejects authorization requests that fail
its local validation rules. The client receives a valid ISO 8583
response with the corresponding DE39 response code, and the request
is not forwarded to the upstream authorizer.

However, the transaction record in the SQLite database remains in
`PENDING` instead of transitioning to `DECLINED`.

Evidence after python3 week11/day01/test_acceptance.py build/gateway gateway/schema.sql --scenario local:

AssertionError: SQLite mismatch:
expected=[('005001', 'DECLINED', '61'), ('005002', 'DECLINED', '14'), ('005003', 'DECLINED', '03')]
actual=[('005001', 'PENDING', None), ('005002', 'PENDING', None), ('005003', 'PENDING', None)]

### Expected Behavior

- The transaction status must transition from `PENDING` to `DECLINED`.
- The corresponding DE39 must be stored as the `outcome_code`.
- The client must receive the correct ISO 8583 response.
- The rejected request must not be forwarded upstream.

### Reproduction

Configure and compile the project in Debug mode:

```bash
cmake -S gateway -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j2
```

Run the local rejection scenario:

```bash
python3 week11/day01/test_acceptance.py \
  build/gateway gateway/schema.sql --scenario local
```

The reported defect is that the transaction remains in `PENDING`
after a local rejection.

## 2. GDB Investigation

The purpose of the investigation is to follow the local rejection
execution path and determine why the database status is not updated.

Start GDB:

```bash
gdb ./build/gateway
```

Configure and run the gateway inside GDB:

```gdb
set args 0.0.0.0:8500 127.0.0.1:8600
run
```

### Useful GDB Commands

| Command | Purpose |
|---------|---------|
| `break` | Set a breakpoint at a relevant function or line. |
| `run` | Start the gateway execution. |
| `next` | Execute the current line without entering a function. |
| `step` | Enter a function to inspect its implementation. |
| `finish` | Execute the remaining code of the current function. |
| `backtrace` | Inspect the function call stack. |
| `frame` | Select a specific stack frame. |
| `info locals` | Inspect local variables. |
| `info args` | Inspect function arguments. |
| `print` | Inspect the value of a variable or expression. |
| `continue` | Resume execution until the next breakpoint. |

### Observed Evidence

#### 1. Setting breakpoints

Breakpoints were placed inside the `record_transaction` function
to inspect its execution and arguments.

```text
Num     Type           Disp Enb Address            What
1       breakpoint     keep y   0x00005f2859f5b2e5 in main(int, char**) at /workspace/gateway/src/main.cpp:24
        breakpoint already hit 1 time
2       breakpoint     keep y   0x00005f2859f70483 in payment_gateway::Session::record_transaction(payment_gateway::ParsedMessage const&, char const*) at /workspace/gateway/src/session.cpp:88
3       breakpoint     keep y   0x00005f2859f709e2 in payment_gateway::Session::record_transaction(payment_gateway::ParsedMessage const&, char const*) at /workspace/gateway/src/session.cpp:105
4       breakpoint     keep y   0x00005f2859f6ffeb in payment_gateway::Session::record_transaction(payment_gateway::ParsedMessage const&, char const*) at /workspace/gateway/src/session.cpp:56
```

#### 2. Inspecting the execution flow

After inspecting the function arguments, I used the `finish`
command to return to the calling function.

```text
Thread 2 "gateway" hit Breakpoint 4, payment_gateway::Session::record_transaction (this=0x7e6c6c000cd0, msg=..., 
    direction=0x5f2859f84ac8 "request") at /workspace/gateway/src/session.cpp:56
56          if(!database_)return;
(gdb) info args
this = 0x7e6c6c000cd0
msg = @0x7e6c73fbfe50: {mti = "0110", present = {_M_elems = {false <repeats 11 times>, true, false, true, false <repeats 23 times>, true, 
      false, true, false <repeats 89 times>}}, fields = {_M_elems = {"", "", "", "", "", "", "", "", "", "", "", "005001", "", "1207", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "000000005001", "", "61", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""}}}
direction = 0x5f2859f84ac8 "request"
```

This revealed that the response was being passed to the
function with an incorrect direction argument.

#### 3. Locating all function calls

```text
(gdb) shell grep -rn "record_transaction(" gateway/src/
gateway/src/session.cpp:55:void Session::record_transaction(const ParsedMessage& msg, const char* direction) {
gateway/src/session.cpp:138:            try { record_transaction(message,direction); }
gateway/src/session.cpp:302:                    record_transaction(request,"request");
--gateway/src/session.cpp:303:                    record_transaction(response,"request");
gateway/src/session.cpp:318:            try { record_transaction(request,"request"); }
gateway/src/session.cpp:340:                record_transaction(response,"response");
(gdb) list session.cpp:55
```



## 3. Root Cause and Correction

### Root Cause

Comparing lines 303 and 340 confirmed that the local rejection
path incorrectly passed `"request"` instead of `"response"`.

The incorrect direction argument prevented the expected SQL
UPDATE operation from being executed. Consequently, the
original transaction remained in the PENDING state instead
of transitioning to DECLINED.


### Minimal Correction

(gdb) shell sed -i '303s/"request"/"response"/' gateway/src/session.cpp
(gdb) shell git diff -- gateway/src/session.cpp

```text
(gdb) shell grep -rn "record_transaction(" gateway/src/
gateway/src/session.cpp:55:void Session::record_transaction(const ParsedMessage& msg, const char* direction) {
gateway/src/session.cpp:138:            try { record_transaction(message,direction); }
gateway/src/session.cpp:302:                    record_transaction(request,"request");
gateway/src/session.cpp:303:                    record_transaction(response,"response");
gateway/src/session.cpp:318:            try { record_transaction(request,"request"); }
gateway/src/session.cpp:340:                record_transaction(response,"response");
(gdb) list session.cpp:55
```

Evidence:
```
root@ce883f4d4cf2:/workspace# git fetch origin
git show origin/w11_dy01:gateway/src/session.cpp | sed -n '300,305p'
                std::string output=framed(parser.compose(response));
                try {
                    record_transaction(request,"request");
                    record_transaction(response,"response");
                } catch(const std::exception& e) {
                    log(std::string("Decline persistence error: ")+e.what());
```

Only the incorrect argument was changed. No modifications
were made to the database schema, protocol, or supplied tests.

### Reasoning

Using GDB, I found that the local rejection response was
incorrectly passed as a "request", preventing the SQL UPDATE.

Changing the argument to "response" allows the existing
logic to update the transaction from PENDING to DECLINED
without modifying other functionality.

## 4. Final Test Results

After applying the correction, rebuild the project:

root@ce883f4d4cf2:/workspace# python3 week11/day01/test_acceptance.py build/gateway gateway/schema.sql --scenario normal
PASS normal: ISO responses, routing and persistence
root@ce883f4d4cf2:/workspace# python3 week11/day01/test_acceptance.py build/gateway gateway/schema.sql --scenario local
PASS local: ISO responses, routing and persistence

Steps:

```bash
cmake --build build -j2
```

### CTest — Unit Tests

```bash
ctest --test-dir build --output-on-failure
```

### Normal Authorization Scenario

```bash
python3 week11/day01/test_acceptance.py \
  build/gateway gateway/schema.sql --scenario normal
```

### Local Rejection Scenario

```bash
python3 week11/day01/test_acceptance.py \
  build/gateway gateway/schema.sql --scenario local
```

### Test Summary

| Test | Expected Result | Actual Result |
|------|-----------------|---------------|
| CTest | All tests pass | PASS (1/1, 100%) |
| Normal authorization | PASS | PASS |
| Local rejection | PASS | PASS |
| Local decline database status | DECLINED | DECLINED |
| Database outcome code | Corresponding DE39 | Correct (61, 14, 03) |
| Local rejection forwarded upstream | No | No |

**Overall result:** All unit and acceptance tests passed successfully.
No regression issues were detected by the supplied tests.

Evidence:
root@ce883f4d4cf2:/workspace# ctest --test-dir build --output-on-failure
Internal ctest changing into directory: /workspace/build
Test project /workspace/build
    Start 1: parser_complete
1/1 Test #1: parser_complete ..................   Passed    0.00 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.01 sec

## 5. Conclusion

GDB helped me identify the root cause by inspecting function
arguments and following the execution flow. A single-line
correction allows locally rejected transactions to transition
from PENDING to DECLINED using the existing database logic.
