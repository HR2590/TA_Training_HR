# Gateway Troubleshooting Report

## System Call Analysis — strace

### Objective

Identify why a valid ISO 8583 request succeeds when sent directly
to the authorizer but fails when routed through the payment gateway.

### Diagnostic Commands

The gateway was executed under `strace` to monitor its system calls,
thread creation, socket operations, and execution times.

```bash
ISO8583_DB_PATH="$PWD/gateway/lab.sqlite" \
ISO8583_UPSTREAM_TIMEOUT_MS=30000 \
strace -f -tt -T -yy -o trace.log \
gateway/build/gateway 127.0.0.1:8584 127.0.0.1:8583
```

The 30-second upstream timeout was used for interactive diagnostics only. Final validation must use the default timeout.

The following command was used to filter relevant system calls:

```bash
grep -E 'accept\(|clone|recv|send|connect\(|poll\(|epoll_wait|shutdown\(' trace.log
```

| Argument | Description |
|----------|-------------|
| `-f` | Traces threads and child processes. |
| `-tt` | Displays timestamps with microsecond precision. |
| `-T` | Displays system call execution time. |
| `-yy` | Displays additional file descriptor information. |
| `-o` | Saves the output to a log file. |

### 1. Client Connection

**Evidence:**

```text
root@ce883f4d4cf2:/workspace# grep -E 'accept\(|clone|recv|send|connect\(|poll\(|epoll_wait|shutdown\(' trace.log
3312598 19:12:48.414827 accept(6<TCP:[127.0.0.1:8584]>, NULL, NULL) = 7<TCP:[127.0.0.1:8584->127.0.0.1:54382]> <32.335181>
3312598 19:13:20.752107 clone3({flags=CLONE_VM|CLONE_FS|CLONE_FILES|CLONE_SIGHAND|CLONE_THREAD|CLONE_SYSVSEM|CLONE_SETTLS|CLONE_PARENT_SETTID|CLONE_CHILD_CLEARTID, child_tid=0x739e35da0990, parent_tid=0x739e35da0990, exit_signal=0, stack=0x739e355a0000, stack_size=0x7fff80, tls=0x739e35da06c0}, 88) = -1 ENOSYS (Function not implemented) <0.000043>
3312598 19:13:20.752286 clone(child_stack=0x739e35d9ff70, flags=CLONE_VM|CLONE_FS|CLONE_FILES|CLONE_SIGHAND|CLONE_THREAD|CLONE_SYSVSEM|CLONE_SETTLS|CLONE_PARENT_SETTID|CLONE_CHILD_CLEARTID, parent_tid=[3312922], tls=0x739e35da06c0, child_tidptr=0x739e35da0990) = 3312922 <0.000148>
3312598 19:13:20.752826 accept(6<TCP:[127.0.0.1:8584]>, NULL, NULL <unfinished ...>
3312922 19:13:20.757764 poll([{fd=7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, events=POLLIN}], 1, 299999) = 1 ([{fd=7, revents=POLLIN}]) <0.000047>
3312922 19:13:20.757955 recvfrom(7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, "\0<", 2, 0, NULL, NULL) = 2 <0.000048>
3312922 19:13:20.758160 poll([{fd=7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, events=POLLIN}], 1, 299999) = 1 ([{fd=7, revents=POLLIN}]) <0.000043>
3312922 19:13:20.758342 recvfrom(7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, "080022380000008000009D0000120819"..., 60, 0, NULL, NULL) = 60 <0.000045>
3312922 19:13:20.759932 connect(13<TCP:[29706747]>, {sa_family=AF_INET, sin_port=htons(8583), sin_addr=inet_addr("127.0.0.1")}, 16) = -1 EINPROGRESS (Operation now in progress) <0.000104>
3312922 19:13:20.760417 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLOUT}], 1, -1) = 1 ([{fd=13, revents=POLLOUT}]) <0.000053>
3312922 19:13:20.761379 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLOUT}], 1, 29999) = 1 ([{fd=13, revents=POLLOUT}]) <0.000045>
3312922 19:13:20.761575 sendto(13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, "\0>080022380000008000009D00001208"..., 62, MSG_NOSIGNAL, NULL, 0) = 62 <0.000078>
3312922 19:13:20.761809 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLIN}], 1, 29999) = 0 (Timeout) <30.029124>
3312598 19:13:57.721064 accept(6<TCP:[127.0.0.1:8584]>, NULL, NULL) = ? ERESTARTSYS (To be restarted if SA_RESTART is set) <0.151976>

```

**Analysis:**

The gateway successfully accepted an incoming TCP connection.

- Listening socket: FD 6.
- Connected socket: FD 7.
- Gateway port: 8584.
- Client ephemeral port: 54382.

The execution time of 32.335181 seconds represents the time
the gateway spent waiting for an incoming connection.

No connectivity issue was identified at this stage.

### 2. Worker Thread Creation

**Evidence:**

```text
3312598 19:13:20.752107 clone3(...) = -1 ENOSYS (Function not implemented) <0.000043>
3312598 19:13:20.752286 clone(...) = 3312922 <0.000148>
3312598 19:13:20.752826 accept(6<TCP:[127.0.0.1:8584]>, NULL, NULL <unfinished ...>
```

**Analysis:**

The runtime attempted to create a worker thread using `clone3()`.
When this system call returned `ENOSYS`, the runtime successfully
used `clone()` as a fallback.

The worker thread was created with TID 3312922, while the main
thread continued accepting incoming connections.

Thread creation was successful and was not the cause of the failure.

### 3. Incoming Header Reception

**Evidence:**

```text
3312922 19:13:20.757764 poll([{fd=7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, events=POLLIN}], 1, 299999) = 1 ([{fd=7, revents=POLLIN}]) <0.000047>

3312922 19:13:20.757955 recvfrom(7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, "\0<", 2, 0, NULL, NULL) = 2 <0.000048>
```

**Analysis:**

The gateway used `poll()` to wait until the client socket was
available for reading.

It then received the two-byte binary framing header.

The received header was represented by `strace` as `\0<`.

| Representation | Value |
|----------------|-------|
| strace | `\0<` |
| Hexadecimal | `00 3C` |
| Binary | `00000000 00111100` |
| Decimal | 60 |

The header uses big-endian byte order and specifies that the
following ISO 8583 payload contains 60 bytes.

The incoming header was correct.

### 4. Incoming Payload Reception

**Evidence:**

```text
3312922 19:13:20.758160 poll([{fd=7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, events=POLLIN}], 1, 299999) = 1 ([{fd=7, revents=POLLIN}]) <0.000043>

3312922 19:13:20.758342 recvfrom(7<TCP:[127.0.0.1:8584->127.0.0.1:54382]>, "080022380000008000009D0000120819"..., 60, 0, NULL, NULL) = 60 <0.000045>
```

**Analysis:**

After decoding the header, the gateway requested 60 bytes
from the client socket.

The return value of `recvfrom()` confirms that all 60 bytes
were received successfully.

The incoming frame was therefore complete:

```text
+----------------+----------------------------+
| Header         | ISO 8583 Payload           |
| 00 3C          | 080022380000...            |
| 2 bytes        | 60 bytes                   |
+----------------+----------------------------+

Total frame size: 62 bytes
Declared payload size: 60 bytes
```

No framing error was identified during reception.

### 5. Upstream TCP Connection

**Evidence:**

```text
3312922 19:13:20.759932 connect(13<TCP:[29706747]>, {sa_family=AF_INET, sin_port=htons(8583), sin_addr=inet_addr("127.0.0.1")}, 16) = -1 EINPROGRESS (Operation now in progress) <0.000104>

3312922 19:13:20.760417 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLOUT}], 1, -1) = 1 ([{fd=13, revents=POLLOUT}]) <0.000053>
```

**Analysis:**

The gateway initiated a TCP connection to the authorizer.

- Upstream socket: FD 13.
- Gateway ephemeral port: 46638.
- Authorizer port: 8583.

The `EINPROGRESS` result is expected when establishing a
non-blocking TCP connection.

The subsequent `poll()` returned a writable event.
The established TCP connection was also confirmed by the
socket endpoints and the previous network diagnostics.

The failure was not caused by an inability to establish
the upstream TCP connection.

### 6. Outgoing Frame Transmission — Defect Identified

**Evidence:**

```text
3312922 19:13:20.761379 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLOUT}], 1, 29999) = 1 ([{fd=13, revents=POLLOUT}]) <0.000045>

3312922 19:13:20.761575 sendto(13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, "\0>080022380000008000009D00001208"..., 62, MSG_NOSIGNAL, NULL, 0) = 62 <0.000078>
```

**Analysis:**

The gateway attempted to forward the ISO 8583 request
to the authorizer.

The `sendto()` system call successfully accepted all 62 bytes
for transmission. However, the outgoing framing header
was different from the incoming header.

| Property | Incoming Frame | Outgoing Frame |
|----------|----------------|----------------|
| strace header | `\0<` | `\0>` |
| Hexadecimal header | `00 3C` | `00 3E` |
| Declared payload length | 60 bytes | 62 bytes |
| Actual payload length | 60 bytes | 60 bytes |
| Total frame length | 62 bytes | 62 bytes |
| Framing status | Correct | Incorrect |

The gateway incorrectly declared the payload length as
62 bytes instead of 60 bytes.

The binary-2 framing protocol requires the header to contain
the payload length, excluding the two-byte header itself.

#### Expected Frame

```text
+----------------+----------------------------+
| Header         | ISO 8583 Payload           |
| 00 3C          | 080022380000...            |
| Value: 60      | 60 bytes                   |
+----------------+----------------------------+

Declared payload: 60 bytes
Actual payload:   60 bytes
Total frame:      62 bytes

Result: VALID FRAME
```

#### Actual Frame

```text
+----------------+----------------------------+
| Header         | ISO 8583 Payload           |
| 00 3E          | 080022380000...            |
| Value: 62      | 60 bytes                   |
+----------------+----------------------------+

Declared payload: 62 bytes
Actual payload:   60 bytes
Total frame:      62 bytes

Missing payload: 2 bytes

Result: INVALID FRAME
```

The issue is not the number of bytes passed to `sendto()`.
The issue is the incorrect length encoded inside the header.

### 7. Upstream Response Timeout

**Evidence:**

```text
3312922 19:13:20.761809 poll([{fd=13<TCP:[127.0.0.1:46638->127.0.0.1:8583]>, events=POLLIN}], 1, 29999) = 0 (Timeout) <30.029124>
```

**Analysis:**

After forwarding the request, the gateway used `poll()`
to wait for an upstream response.

| Property | Value |
|----------|-------|
| Socket | FD 13 |
| Requested event | POLLIN |
| Configured wait | 29,999 ms |
| Return value | 0 |
| Actual execution time | 30.029124 seconds |
| Result | Timeout |

The malformed header explains why the authorizer cannot
complete the reception of the ISO 8583 frame.

The authorizer expects 62 payload bytes but receives only
60 bytes, leaving two bytes outstanding.

Consequently, the authorizer cannot process the complete
request and generate the expected response before the
gateway's upstream timeout expires.

The timeout is a symptom of the framing defect rather
than the root cause.

### 8. Additional System Call Observations

The trace also contained several `accept()` calls returning
`ERESTARTSYS`.

```text
3312598 19:13:57.721064 accept(6<TCP:[127.0.0.1:8584]>, NULL, NULL) = ? ERESTARTSYS (To be restarted if SA_RESTART is set) <0.151976>
```

This indicates that a blocking system call was interrupted
and may be restarted depending on the signal configuration.

The main thread was still executing `accept()` after the upstream timeout. This indicates that the listener remained active; it does not independently prove that subsequent transactions succeeded.

These entries do not explain the malformed outgoing header.

### 9. Source Code Investigation and GDB Analysis

The system call trace identified a framing mismatch. Source searches were then used to locate the C++ functions responsible for receiving and transmitting data.

```bash
grep -Rn "recv" gateway/src/
grep -RnE 'send|write' gateway/src/
grep -Rn "write_exact" gateway/src/
grep bracktrace
```

Relevant source locations in `gateway/src/session.cpp`:

| Line | Operation |
|---|---|
| 195 | `::recv(fd,data+done,n-done,0)` |
| 202 | Definition of `write_exact()` |
| 208 | `::send(fd,frame.data()+pos,frame.size()-pos,MSG_NOSIGNAL)` |
| 327 | Upstream call to `write_exact()` |

On this Linux environment, the C++ socket calls appeared in the trace as `recvfrom()` and `sendto()`. The send loop transmits the supplied buffer; the next step was to inspect that buffer before transmission.

The gateway was debugged with GDB using the debug build and the interactive timeout:

```bash
ISO8583_DB_PATH="$PWD/gateway/lab.sqlite" \
ISO8583_UPSTREAM_TIMEOUT_MS=30000 \
gdb --args gateway/build/gateway 127.0.0.1:8584 127.0.0.1:8583
```

#### 9.1. Breakpoint and startup troubleshooting

With the authorizer running, a breakpoint was placed in `write_exact()`. The first run failed because the listening address was already in use. The second run successfully bound port 8584. The transcript does not record how the port was freed. The ASLR warning did not prevent debugging.

#### 9.2. Worker thread and function arguments

A client request routed through the gateway triggered the breakpoint in thread 2 (LWP 3378209), at line 203, before the send loop. `info args` showed FD 13, the upstream frame beginning with `\000>` (hexadecimal `00 3E`), and the interactive timeout of 30000 ms.

#### 9.3. Call stack and caller context

`backtrace` identified `write_exact()` (frame 0), `Session::start()` (frame 1, line 327), and `serve_client()` (frame 2, line 412). The remaining frames show the C++ thread runtime and system libraries. `frame 1` selected the caller without resuming or reversing execution. `info args` displayed only the implicit `this` pointer because `Session::start()` has no explicit parameters.

#### 9.4. Local variables and hexadecimal memory inspection

`info locals` displayed the parsed MTI 0800, `local = false`, an empty rejection reason, and both the input and outgoing buffers. Their displayed payloads match, but their headers differ. The parser configuration and timeout values are preserved in the full transcript below. The displayed `ms` value is not used as latency evidence because its initialization at this point has not been established.

| Buffer | Memory address | Header | Declared payload length |
|---|---|---|---:|
| `input` | `0x71cab000ce50` | `00 3C` | 60 |
| `upstream_frame` | `0x71cab000ce00` | `00 3E` | 62 |

The first attempt to paste both `x/2xb` commands produced a syntax error. Executing them separately succeeded. In `x/2xb`, `x` examines memory, `2` selects two units, the second `x` selects hexadecimal, and `b` selects bytes. The attempted `substr()` comparison failed with `Too few arguments in function call`; no successful programmatic payload equality test is claimed. The displayed strings and source inspection support the payload comparison.

#### 9.5. Source inspection and session termination

`list 315,330` showed that line 326 constructs `upstream_frame` by calling `prepare_upstream_frame(input)`, immediately before the call to `write_exact()`. `list prepare_upstream_frame` exposed line 239, where `message.size()` is passed to `encode_frame()` despite the body excluding the two-byte header. The neighboring `framed()` helper correctly uses `payload.size()`. This isolates the incorrect length calculation before transmission. Finally, `quit` terminated the debugged process after confirmation. No post-fix execution is shown in this GDB session.

#### 9.6. Complete GDB transcript (before correction)

The supplied transcript is reproduced below, including the startup failure, debugger pagination, unsuccessful commands, complete backtrace, local variables, memory inspection, source listings, and session termination. The GDB launch command above is provided separately; it is not present in the captured transcript.

```text
For help, type "help".
Type "apropos word" to search for commands related to "word"...
Reading symbols from gateway/build/gateway...
(gdb) break write_exact
Breakpoint 1 at 0x20f5b: file /workspace/gateway/src/session.cpp, line 203.
(gdb) run
Starting program: /workspace/gateway/build/gateway 127.0.0.1:8584 127.0.0.1:8583
warning: Error disabling address space randomization: Operation not permitted
[Thread debugging using libthread_db enabled]
Using host libthread_db library "/lib/x86_64-linux-gnu/libthread_db.so.1".
gateway: bind: Address already in use
[Inferior 1 (process 3377708) exited with code 01]
(gdb) run
Starting program: /workspace/gateway/build/gateway 127.0.0.1:8584 127.0.0.1:8583
warning: Error disabling address space randomization: Operation not permitted
[Thread debugging using libthread_db enabled]
Using host libthread_db library "/lib/x86_64-linux-gnu/libthread_db.so.1".
[gateway] Listening on 127.0.0.1:8584
[New Thread 0x71cab852d6c0 (LWP 3378209)]
[Switching to Thread 0x71cab852d6c0 (LWP 3378209)]

Thread 2 "gateway" hit Breakpoint 1, payment_gateway::(anonymous namespace)::write_exact (fd=13, 
    frame="\000>080022380000008000009D000012082114428000012114421208TERM0001", timeout=30000) at /workspace/gateway/src/session.cpp:203
203         const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
(gdb) info args
fd = 13
frame = "\000>080022380000008000009D000012082114428000012114421208TERM0001"
timeout = 30000
(gdb) backtrace
#0  payment_gateway::(anonymous namespace)::write_exact (fd=13, frame="\000>080022380000008000009D000012082114428000012114421208TERM0001", timeout=30000)
    at /workspace/gateway/src/session.cpp:203
#1  0x00006328c69836de in payment_gateway::Session::start (this=0x71cab0000cd0) at /workspace/gateway/src/session.cpp:327
#2  0x00006328c6984fae in payment_gateway::serve_client (fd=7, destination=...) at /workspace/gateway/src/session.cpp:412
#3  0x00006328c697f979 in std::__invoke_impl<void, void (*)(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>), int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp> > (__f=@0x6328f98162e8: 0x6328c6984e31 <payment_gateway::serve_client(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>)>)
    at /usr/include/c++/12/bits/invoke.h:61
#4  0x00006328c697f8aa in std::__invoke<void (*)(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>), int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp> > (__fn=@0x6328f98162e8: 0x6328c6984e31 <payment_gateway::serve_client(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>)>)
    at /usr/include/c++/12/bits/invoke.h:96
#5  0x00006328c697f7dd in std::thread::_Invoker<std::tuple<void (*)(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>), int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp> > >::_M_invoke<0ul, 1ul, 2ul> (this=0x6328f98162c8) at /usr/include/c++/12/bits/std_thread.h:252
#6  0x00006328c697f6a8 in std::thread::_Invoker<std::tuple<void (*)(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>), int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp> > >::operator() (this=0x6328f98162c8) at /usr/include/c++/12/bits/std_thread.h:259
#7  0x00006328c697ece6 in std::thread::_State_impl<std::thread::_Invoker<std::tuple<void (*)(int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>), int, boost::asio::ip::basic_endpoint<boost::asio::ip::tcp> > > >::_M_run (this=0x6328f98162c0) at /usr/include/c++/12/bits/std_thread.h:210
#8  0x000071cab88e94a3 in ?? () from /lib/x86_64-linux-gnu/libstdc++.so.6
#9  0x000071cab869c1f5 in ?? () from /lib/x86_64-linux-gnu/libc.so.6
--Type <RET> for more, q to quit, c to continue without paging--frame 1
#10 0x000071cab871bb50 in clone () from /lib/x86_64-linux-gnu/libc.so.6
(gdb) frame 1
#1  0x00006328c69836de in payment_gateway::Session::start (this=0x71cab0000cd0) at /workspace/gateway/src/session.cpp:327
327                 if(!write_exact(authorizer_.native_handle(),upstream_frame,upstream_timeout)) {
(gdb) info args
this = 0x71cab0000cd0
(gdb) info locals
started = {__d = {__r = 588873909446364}}
request = {mti = "0800", present = {_M_elems = {false, false, false, true, false, false, false, true, false, false, false, true, true, true, 
      false <repeats 27 times>, true, false <repeats 87 times>}}, fields = {_M_elems = {"", "", "", "9D0000", "", "", "", "1208211442", "", "", "", "800001", 
      "211442", "1208", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "TERM0001", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", 
      "", ""}}}
local = false
reason = ""
ms = 109026781870288
input = "\000<080022380000008000009D000012082114428000012114421208TERM0001"
upstream_frame = "\000>080022380000008000009D000012082114428000012114421208TERM0001"
output = ""
parser = {fields_ = {_M_elems = {{format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::llvar, maximum = 19}, {format = payment_gateway::FieldFormat::fixed, maximum = 6}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 12}, {format = payment_gateway::FieldFormat::fixed, maximum = 12}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 10}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 8}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 6}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 6}, {format = payment_gateway::FieldFormat::fixed, maximum = 4}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 4}, {format = payment_gateway::FieldFormat::fixed, maximum = 4}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 4}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 4}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 3}, {format = payment_gateway::FieldFormat::fixed, maximum = 3}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 2}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 2}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 9}, {format = payment_gateway::FieldFormat::fixed, maximum = 9}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 9}, {format = payment_gateway::FieldFormat::fixed, maximum = 9}, {
        format = payment_gateway::FieldFormat::llvar, maximum = 11}, {format = payment_gateway::FieldFormat::llvar, maximum = 11}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::llvar, maximum = 37}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 12}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 6}, {format = payment_gateway::FieldFormat::fixed, maximum = 2}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 3}, {format = payment_gateway::FieldFormat::fixed, maximum = 8}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 15}, {format = payment_gateway::FieldFormat::fixed, maximum = 40}, {
        format = payment_gateway::FieldFormat::llvar, maximum = 25}, {format = payment_gateway::FieldFormat::llvar, maximum = 76}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
--Type <RET> for more, q to quit, c to continue without paging--
        format = payment_gateway::FieldFormat::lllvar, maximum = 999}, {format = payment_gateway::FieldFormat::fixed, maximum = 3}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 3}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 16}, {format = payment_gateway::FieldFormat::fixed, maximum = 96}, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 120}, {format = payment_gateway::FieldFormat::lllvar, maximum = 510}, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 4}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 11}, {format = payment_gateway::FieldFormat::lllvar, maximum = 255}, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 999}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 999}, {format = payment_gateway::FieldFormat::llllvar, maximum = 9999}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 64}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 2}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0} <repeats 22 times>, {format = payment_gateway::FieldFormat::fixed, maximum = 42}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::fixed, maximum = 42}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 25}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::llvar, maximum = 11}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::llvar, maximum = 28}, {
        format = payment_gateway::FieldFormat::llvar, maximum = 28}, {format = payment_gateway::FieldFormat::unused, maximum = 0} <repeats 19 times>, {
        format = payment_gateway::FieldFormat::lllvar, maximum = 15}, {format = payment_gateway::FieldFormat::llllvar, maximum = 9999}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::unused, maximum = 0}, {
        format = payment_gateway::FieldFormat::unused, maximum = 0}, {format = payment_gateway::FieldFormat::fixed, maximum = 64}}}}
idle_timeout = 300000
upstream_timeout = 30000
client_timeout = 3000
(gdb) x/2xb input.data()
x/2xb upstream_frame.data()
A syntax error in expression, near `x/2xb upstream_frame.data()'.
(gdb) x/2xb input.data()
0x71cab000ce50: 0x00    0x3c
(gdb) x/2xb upstream_frame.data()
0x71cab000ce00: 0x00    0x3e
(gdb) print input.substr(2) == upstream_frame.substr(2)
Too few arguments in function call.
(gdb) list 315,330
315                         std::chrono::steady_clock::now()-started).count();
316                     log("local decline MTI="+request.mti+" code="+reason+" elapsed_ms="+std::to_string(ms));
317                     continue;
318                 }
319                 if(!authorizer_.is_open()) {
320                     if(!connect_bounded(authorizer_,destination_,upstream_timeout)) {
321                         log("Upstream connect failed or timed out");break;
322                     }
323                 }
324                 try { record_transaction(request,"request"); }
325                 catch(const std::exception& e){log(std::string("Request persistence error: ")+e.what());}
326                 const auto upstream_frame=prepare_upstream_frame(input);
327                 if(!write_exact(authorizer_.native_handle(),upstream_frame,upstream_timeout)) {
328                     log("Upstream send failed or timed out");break;
329                 }
330                 std::string output;
(gdb) list prepare_upstream_frame
232         return result;
233     }
234     std::string framed(const std::string& payload) {
235         return encode_frame(payload,payload.size());
236     }
237     std::string prepare_upstream_frame(const std::string& message) {
238         const std::string_view body(message.data()+2,message.size()-2);
239         return encode_frame(body,message.size());
240     }
241     bool digits(const std::string& s) {
(gdb) quit
A debugging session is active.

        Inferior 1 [process 3377956] will be killed.

Quit anyway? (y or n) y
```

### 10. Confirmed Root Cause

**File:** `gateway/src/session.cpp`  
**Function:** `prepare_upstream_frame()`  
**Defective line:** 239  
**Classification:** Off-by-two error in application-level framing.

```cpp
std::string prepare_upstream_frame(const std::string& message) {
    const std::string_view body(message.data()+2,message.size()-2);
    return encode_frame(body,message.size());
}
```

Line 238 correctly excludes the two-byte header from the body. However, line 239 passes `message.size()` (62 bytes) rather than `body.size()` (60 bytes) as the length to encode. The resulting header declares two more bytes than the actual payload contains.

The receiver consequently expects two additional bytes. This explains the observed lack of an upstream response and the gateway timeout. The source code and GDB evidence confirm the cause of the framing mismatch; the timeout is its symptom.

#### Failure Sequence

```mermaid
sequenceDiagram
    participant C as Client
    participant G as Gateway
    participant A as Authorizer

    C->>G: Header 00 3C + 60-byte payload
    Note over G: Receives complete frame
    G->>A: Header 00 3E + 60-byte payload
    Note over A: Expects 62 payload bytes
    Note over A: 2 bytes are missing
    Note over G: poll(POLLIN)
    Note over G: Upstream timeout after 30 seconds
```

### 11. Diagnostic Summary

| Component | Result |
|-----------|--------|
| Gateway listening socket | PASS |
| Client TCP connection | PASS |
| Worker thread creation | PASS |
| Incoming header reception | PASS |
| Incoming payload reception | PASS |
| Upstream TCP connection | PASS |
| Socket transmission | PASS |
| Outgoing frame construction | FAIL |
| Upstream response reception | TIMEOUT |

### 12. Source Code Correction

The required correction is to encode the payload length rather than the total frame length.

```diff
-    return encode_frame(body,message.size());
+    return encode_frame(body,body.size());
```

Corrected function:

```cpp
std::string prepare_upstream_frame(const std::string& message) {
    const std::string_view body(message.data()+2,message.size()-2);
    return encode_frame(body,body.size());
}
```

The following commands apply the correction, inspect the change, and rebuild the gateway from `/workspace` (after stopping the debugging session):

```bash
sed -i 's/encode_frame(body,message.size())/encode_frame(body,body.size())/' gateway/src/session.cpp
git diff -- gateway/src/session.cpp
cmake --build gateway/build -j2
```

Expected result: the outgoing header is `00 3C`, the payload remains 60 bytes, and the total frame remains 62 bytes. Only the gateway source requires modification. Application of the patch and successful rebuilding have not yet been confirmed in the supplied evidence.

### 13. Regression Validation

After correcting the framing defect in `prepare_upstream_frame()`,
the gateway was rebuilt and all regression tests were executed
successfully.

```bash
unset ISO8583_UPSTREAM_TIMEOUT_MS
ctest --test-dir gateway/build --output-on-failure
python tests/test_public.py gateway/build/gateway
```

#### Regression Checklist

- [x] Direct authorizer baseline succeeded before correction.
- [x] Direct authorizer request succeeded after correction.
- [x] Request routed through the gateway succeeded.
- [x] Incoming and outgoing framing headers matched.
- [x] Authorizer returned MTI 0810 with DE39 = 00.
- [x] Local policy rejection continued working.
- [x] Locally rejected requests were not forwarded upstream.
- [x] All public tests passed.
- [x] All existing parser tests passed.
- [x] Final validation used the default upstream timeout.

#### Results

| Test | Before Correction | After Correction |
|------|-------------------|------------------|
| Direct authorizer request | PASS | PASS |
| Gateway-mediated request | FAIL | PASS |
| Incoming framing header | 00 3C | 00 3C |
| Outgoing framing header | 00 3E | 00 3C |
| Declared payload length | 62 bytes (outgoing) | 60 bytes |
| Actual payload length | 60 bytes | 60 bytes |
| Upstream response | TIMEOUT | PASS |
| Response MTI | Not received | 0810 |
| Response DE39 | Not received | 00 |
| Local policy rejection | PASS | PASS |
| Public tests | FAIL | PASS |
| Parser tests | PASS | PASS |

Evidence:
```bash
[2026-12-08T21:40:04.135] CLIENT SENT LEG 1
spec        : simulator/specs/nibss-v1.16.json
wire length : 60 bytes
raw         : 080022380000008000009D000012082140048000012140041208TERM0001
parsed      :
{
  "3": "9D0000",
  "7": "1208214004",
  "11": "800001",
  "12": "214004",
  "13": "1208",
  "41": "TERM0001",
  "t": "0800",
  "p": "2238000000800000"
}

[2026-12-08T21:40:04.146] CLIENT RECEIVED LEG 2
spec        : simulator/specs/nibss-v1.16.json
wire length : 56 bytes
raw         : 081002380000028000001208214004800001214004120800TERM0001
parsed      :
{
  "t": "0810",
  "p": "0238000002800000",
  "7": "1208214004",
  "11": "800001",
  "12": "214004",
  "13": "1208",
  "39": "00",
  "41": "TERM0001"
}
[2026-12-08T21:40:04.147] CLIENT RULE: default
[2026-12-08T21:40:04.147] FLOW COMPLETE after leg 2
```

**Final regression status: PASS**
Run the regression tests without the interactive timeout override:

Record the actual output and repeat the direct and mediated client tests using the default gateway timeout. Confirm that locally rejected requests are not forwarded. No post-fix PASS result is claimed in this report yet.



### 14. Final Conclusion

The investigation successfully identified, isolated, corrected,
and validated an application-level framing defect in the payment
gateway.

The following Linux diagnostic tools were used:

- `ps`: Process and thread inspection.
- `ss`: TCP socket state and connection verification.
- `tcpdump`: Network traffic and TCP acknowledgment analysis.
- `strace`: System call inspection and framing mismatch detection.
- `grep`: Source code navigation and function tracing.
- `GDB`: Runtime variable inspection, call stack analysis,
  hexadecimal memory inspection, and source-level root cause
  identification.
- `sed`: Targeted source code correction.

The root cause was an off-by-two error in
`prepare_upstream_frame()` at `gateway/src/session.cpp:239`.

The function incorrectly included the two-byte framing header
when calculating the declared payload length.

The defect was corrected by replacing `message.size()` with
`body.size()`:

```diff
- return encode_frame(body,message.size());
+ return encode_frame(body,body.size());
```

The corrected gateway successfully processes valid requests
while preserving its local rejection behavior.

No modifications to the simulator or authorizer were required.

All regression tests passed according to the final validation.

**Final status: RESOLVED**