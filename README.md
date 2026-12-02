# Week 10, Day 3 — ISO 8583 Parser (C++17)

This repository begins with the **completed Day 2 TCP gateway**. Its networking
code is provided so that you can concentrate on the ISO 8583 message parser.

## What you receive

- `include/iso8583_parser.hpp`: the complete public class interface and its contracts.
- `src/iso8583_parser.cpp`: function bodies with numbered `TODO` markers.
- `include/{session,gateway,logger}.hpp` and corresponding `.cpp` files:
  the working Day 2 reference gateway.
- `CMakeLists.txt`: builds the gateway and the standalone parser library.
- `tests/parser_tests.cpp`: public tests for the parser.
- `Day_03_Student_Worksheet.md`: assignment and five secure-coding questions.

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The starter **compiles**, but the parser tests intentionally fail until the
`TODO` implementations are complete.

## Important boundaries

1. The parser receives an entire ISO **payload**. Do not include the two-byte
   TCP length header in `Iso8583Parser::parse()`.
2. Use the NIBSS POS Interface v1.16 specification supplied in the lab.
   Never assume that another ISO 8583 profile has identical field formats.
   The [official NIBSS specification](https://nibss-plc.com.ng/wp-content/uploads/2023/03/pos-interface-specification-ver-1-161.pdf)
   is also available online.
3. The bitmap in this exercise uses 16 ASCII hexadecimal characters per
   64-bit bitmap. Support primary and secondary bitmaps.
4. Only decode fields. No Luhn checks, authorization logic, SQL, or response
   generation is required today.
5. Do not silently accept truncated data, unknown fields or leftover bytes.
   Throw `ParseError` and do not return partial results.
6. The Day 2 gateway continues forwarding bytes unchanged. The parser is a
   separate component; do not modify transaction contents while parsing.

Keep the given class and function signatures. Automated grading calls them
directly, so replacing the interface will make otherwise working code harder
to grade.


## Secure Coding Questions (25 points)

### 1. FIXED Field Bounds Validation

**Question:** Why is it unsafe to call `substr(offset, 6)` without
checking the remaining length?

**Answer:** If only five bytes remain, `substr()` returns fewer bytes
than expected without reporting an error. This could cause the parser
to accept an invalid field or advance the offset incorrectly.

A safe bounds check is:

```cpp
if (offset > wire.size() || length > wire.size() - offset) {
    throw ParseError("Truncated fixed field");
}
```

### 2. Integer Overflow Prevention

**Question:** Why can `offset + length > wire.size()` be an unsafe
bounds check?

**Answer:** Since `std::size_t` is an unsigned integer type, adding
two large values can cause integer wraparound, allowing an invalid
bounds check to pass.

A safer approach is:

```cpp
if (offset > wire.size() || length > wire.size() - offset) {
    throw ParseError("Invalid field length");
}
```

Checking the offset first also prevents unsigned underflow.

### 3. Fixed-Size Buffer Overflow

**Question:** What happens when a function copies 24 bytes into
`char buffer[16]`?

**Answer:** The function writes eight bytes outside the allocated
buffer, causing undefined behavior and potentially corrupting
adjacent memory. Under certain conditions, this could allow an
attacker to modify the program's control flow and execute arbitrary
code.

One defense is to validate the incoming data length against the
buffer capacity before copying.

### 4. Dynamic Buffer Overflow

**Question:** What is the risk of using an untrusted
`declared_length` in `std::memcpy()`?

**Answer:** Although `std::vector` manages memory automatically,
`std::memcpy()` does not perform bounds checking. An invalid
declared length could cause a buffer overflow or an out-of-bounds
read.

Before copying, the parser must verify that:

- The declared length does not exceed the destination buffer size.
- The declared length does not exceed the available input bytes.
- The declared length complies with the field specification.

### 5. Format-String Injection

**Question:** Why is `std::printf(received_text)` unsafe?

**Answer:** An attacker could include format specifiers such as
`%x`, `%s`, or `%n` in the received text, potentially causing
unauthorized memory reads, memory corruption, or application crashes.

Using a constant format string is safer:

```cpp
std::printf("%s", received_text);
```

This treats the received text as data rather than formatting
instructions.

Additionally, the application must:

- Ensure that the string is null-terminated.
- Limit the amount of logged data.
- Sanitize control characters.
- Mask sensitive information such as PANs.
- Never log PIN blocks or other sensitive authentication data.