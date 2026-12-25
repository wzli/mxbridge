# mxbridge

Minimal X-macro publish/subscribe and embedded message bridging framework in C, built on [`mxgen`](https://github.com/wzli/mxgen).

`mxbridge` uses [X-Macros](https://en.wikipedia.org/wiki/X_Macro) to generate message IDs, per-type subscriber queues, serialization/deserialization dispatch, and frame-bridging glue from a single message list. The library itself consists of two headers ([`mxbridge.h`](./include/mxbridge.h) and [`pubsub.h`](./include/pubsub.h), 134 lines combined) and depends only on the `mxgen` submodule and the C standard library (`-lm` for the example build).

## Overview

### Use Cases

- Eliminate boilerplate code required for messaging between embedded devices by handling:
  - Generation of message IDs when converting to and from byte frames.
  - Generation of serialization/deserialization methods for each message type (via `mxgen`).
  - Calling the correct serialization/deserialization function for each message type.
  - Calling the correct `MessageHandler` callbacks when a message type is received.
- Consolidate callbacks across a system with a lightweight publish/subscribe layer.
- Keep bridge message definitions centralized and portable for cross-platform communication.

### Message Flow

```mermaid
flowchart LR
    Pub["Publisher"] -->|"message_publish"| PubSub["pubsub (TYPE_subscribers)"]
    PubSub -->|"MessageHandler"| Local["Local Subscribers"]
    PubSub -->|"TYPE_bridge_send"| EP["Bridge Endpoint (FrameEndpoint)"]
    EP -->|"TYPE_serialize"| Frame["Frame: [id][payload]"]
    Frame -->|"frame_handler"| Rx["bridge_receive_frame"]
    Rx -->|"deserialize and publish"| Remote["Remote Subscribers"]
```

Each outbound bridge frame starts with a 2-byte (`MESSAGE_ID_SIZE`) `uint16_t` message ID (`TYPE_ID`) followed immediately by the serialized message payload produced by `TYPE_serialize`. On the receiving side, `bridge_receive_frame` reads the ID, deserializes the payload with `TYPE_deserialize`, verifies that the consumed byte count matches the frame length, and publishes the decoded struct to `TYPE_subscribers` with the caller's `context` as `src_ctx`. To suppress echo loops, `TYPE_bridge_send` returns `BRIDGE_SAME_SRC_DST` without invoking `frame_handler` when `src_ctx == dst->context`.

## Usage

1. Create a header defining your message types with `MXGEN` and registering them in a `BRIDGE_MESSAGES(X)` X-macro list passed to `GEN_BRIDGE_DECLARATION(BRIDGE_MESSAGES)`. See [bridge_def.h](./include/bridge_def.h).
2. In one compilation unit, include that header and invoke `GEN_BRIDGE_IMPLEMENTATION(BRIDGE_MESSAGES)`. See [bridge_impl.c](./src/bridge_impl.c).
3. Call `BRIDGE_SUBSCRIBE_ENDPOINT(TYPE, handler, ctx)` to subscribe a `FrameEndpoint` that sends serialized outbound frames for `TYPE`.
4. Call `message_subscribe(TYPE_subscribers, handler, ctx)` to subscribe a `MessageHandler` that receives deserialized messages.
5. Call `bridge_receive_frame(frame, len, context)` when a byte frame arrives to deserialize it and publish it to subscribed handlers.
6. Call `message_publish(TYPE_subscribers, &msg, src_ctx)` to publish a message to all subscribed handlers for `TYPE`.
7. When a `FrameEndpoint` is subscribed, it serializes the message into `[id][payload]` and invokes its `frame_handler` (unless `src_ctx == endpoint.context`).
8. See the loopback example in [test.c](./src/test.c).

### Minimal Example Definition

```c
#include "mxbridge.h"

#define TYPEDEF_MsgA(X, _) \
    X(int32_t, a, )        \
    X(int32_t, b, )
MXGEN(struct, MsgA)

#define BRIDGE_MESSAGES(X) \
    X(MsgA, 10)
GEN_BRIDGE_DECLARATION(BRIDGE_MESSAGES)
```

In a single `.c` file:

```c
#include "bridge_def.h"
GEN_BRIDGE_IMPLEMENTATION(BRIDGE_MESSAGES)
```

## API & Macro Reference

### `include/mxbridge.h`

#### Constants & Types

| Symbol | Definition | Description |
| --- | --- | --- |
| `MESSAGE_ID_SIZE` | `2` | Size in bytes of the leading `uint16_t` message ID in each frame. |
| `BridgeError` | enum | Return codes: `BRIDGE_SUCCESS` (`0`), `BRIDGE_SAME_SRC_DST` (`-1`), `BRIDGE_INVALID_FRAME_LENGTH` (`-2`), `BRIDGE_UNKNOWN_MESSAGE_ID` (`-3`), `BRIDGE_MESSAGE_LENGTH_MISMATCH` (`-4`). |
| `FrameHandler` | `int (*)(const void* frame, int len, void* context)` | Callback invoked to transmit a serialized frame over a transport. |
| `FrameEndpoint` | `struct { FrameHandler frame_handler; void* context; }` | Pairs a transport callback with its endpoint context (also used for loopback filtering). |
| `MessageId` | enum (generated) | Contains `TYPE_ID` for each entry in `BRIDGE_MESSAGES`, ending with `N_MESSAGE_IDS`. |

#### Public Functions & Macros

| Symbol | Signature / Usage | Description |
| --- | --- | --- |
| `GEN_BRIDGE_DECLARATION` | `GEN_BRIDGE_DECLARATION(BRIDGE_MESSAGES)` | Header macro expanding `GEN_BRIDGE_MESSAGE_IDS`, `GEN_BRIDGE_SUBSCRIBER_DECL`, and `GEN_BRIDGE_SEND_DECL`. |
| `GEN_BRIDGE_IMPLEMENTATION` | `GEN_BRIDGE_IMPLEMENTATION(BRIDGE_MESSAGES)` | Source macro (use once) expanding `GEN_BRIDGE_SUBSCRIBER_IMPL`, `GEN_BRIDGE_SEND_IMPL`, and `GEN_BRIDGE_RECEIVE_IMPL`. |
| `BRIDGE_SUBSCRIBE_ENDPOINT` | `BRIDGE_SUBSCRIBE_ENDPOINT(TYPE, HANDLER, CTX)` | Subscribes `TYPE_bridge_send` to `TYPE_subscribers` with a `FrameEndpoint{HANDLER, CTX}`. Note: the macro definition on `master` includes a trailing `;`. |
| `bridge_receive_frame` | `int bridge_receive_frame(const void* frame, int len, void* context)` | Validates frame length, dispatches on the leading `uint16_t` ID, deserializes the payload, verifies consumed length, and calls `message_publish`. |

#### Internal / Generated Macros

| Macro | Purpose |
| --- | --- |
| `GEN_BRIDGE_MESSAGE_IDS` / `GEN_BRIDGE_MESSAGE_IDS_FIELD` | Generates `typedef enum { ..., N_MESSAGE_IDS } MessageId;`. |
| `GEN_BRIDGE_SUBSCRIBER_DECL` / `GEN_BRIDGE_SUBSCRIBER_IMPL` | Declares/defines `MessageSubscriber TYPE_subscribers[(MAX_SUBS) + 1];` (index `0` stores the active subscriber count). |
| `GEN_BRIDGE_SEND_DECL` / `GEN_BRIDGE_SEND_IMPL` | Declares/defines `int TYPE_bridge_send(const TYPE* message, const void* src_ctx, FrameEndpoint* frame_endpoint);` to check `src_ctx == dst->context`, encode `[id][payload]`, and invoke `frame_handler`. |
| `GEN_BRIDGE_RECEIVE_IMPL` / `GEN_BRIDGE_RECEIVE_IMPL_FIELD` | Generates the `switch` body inside `bridge_receive_frame` for every message in `BRIDGE_MESSAGES`. |

### `include/pubsub.h`

| Symbol | Signature | Description |
| --- | --- | --- |
| `MessageHandler` | `int (*)(const void* message, const void* src_ctx, void* dst_ctx)` | Callback signature for local and bridge message subscribers. |
| `MessageSubscriber` | `struct { MessageHandler message_handler; void* context; }` | Subscriber queue entry. Slot `0` of each subscriber array stores the current count. |
| `message_subscribe` | `static inline int message_subscribe(MessageSubscriber* subscribers, MessageHandler handler, void* context)` | Appends a subscriber entry and returns the updated subscriber count. |
| `message_unsubscribe` | `static inline int message_unsubscribe(MessageSubscriber* subscribers, MessageHandler handler, void* context)` | Removes the first matching `(handler, context)` entry by swapping with the last slot; returns the updated count or `-1` if not found. |
| `message_publish` | `static inline int message_publish(MessageSubscriber* subscribers, const void* message, const void* src_ctx)` | Invokes every subscribed handler in order and returns the sum of their return values. |

## Requirements, Build & Run

### Requirements

- C99-compatible compiler (`gcc` or `cc`)
- `make`
- `git` (to fetch the `mxgen` submodule)
- Standard math library (`-lm`, configured in [Makefile](./Makefile))

### Build and Run the Loopback Demo

Clone with submodules:

```bash
git clone --recurse-submodules https://github.com/wzli/mxbridge.git
cd mxbridge
make
./build/test
```

If you cloned without `--recurse-submodules`, initialize `mxgen` first:

```bash
git submodule update --init --recursive
make
./build/test
```

Remove build artifacts:

```bash
make clean
```

`Makefile` configures `CC ?= gcc` and `CFLAGS ?= -std=c99 -Wall -Wextra -Wpedantic -Ofast -DNDEBUG` (override `CFLAGS` on the command line for debug builds, e.g., `make CFLAGS="-std=c99 -Wall -Wextra -Wpedantic -Og -g -DDEBUG"`).

### Example Output

```text
send original message a: {"a":20, "b":40}
received message a: {"a":20, "b":40} src_ctx 0x1 dst_ctx (nil)
loopback frame: id 0 len 10 buf 0x7ffd7e1432ee ctx (nil)
received message a: {"a":20, "b":40} src_ctx (nil) dst_ctx (nil)

send original message b: {"x":-2.5, "y":{"a":34, "b":-22}}
received message b: {"x":-2.5, "y":{"a":34, "b":-22}} src_ctx 0x1 dst_ctx (nil)
loopback frame: id 1 len 14 buf 0x7ffd7e1432ea ctx (nil)
received message b: {"x":-2.5, "y":{"a":34, "b":-22}} src_ctx (nil) dst_ctx (nil)
```

In [test.c](./src/test.c), each message is published with `src_ctx = (void*) 1` while the loopback endpoint is registered with `ctx = NULL`. The local handler runs once for the original publish, `frame_handler` loops the serialized frame back into `bridge_receive_frame` with `context = NULL`, the local handler runs again with `src_ctx = (nil)`, and `TYPE_bridge_send` suppresses a second loopback because `src_ctx == dst->context`.

## Project Structure

| Path | Description |
| --- | --- |
| [`include/mxbridge.h`](./include/mxbridge.h) | Core bridge macros, `BridgeError`, `FrameHandler`, `FrameEndpoint`, and `bridge_receive_frame` declaration. |
| [`include/pubsub.h`](./include/pubsub.h) | Header-only publish/subscribe queue types and inline functions. |
| [`include/mxgen.h`](./include/mxgen.h) | Symlink to `../mxgen/mxgen.h` provided by the `mxgen` submodule. |
| [`include/bridge_def.h`](./include/bridge_def.h) | Example message definitions (`MsgA`, `MsgB`) and `GEN_BRIDGE_DECLARATION`. |
| [`src/bridge_impl.c`](./src/bridge_impl.c) | Single compilation unit invoking `GEN_BRIDGE_IMPLEMENTATION(BRIDGE_MESSAGES)`. |
| [`src/test.c`](./src/test.c) | Loopback test/demo exercising local and bridged message delivery. |
| [`Makefile`](./Makefile) | Builds `./build/test` with C99 flags and `-lm`. |
| [`.gitmodules`](./.gitmodules) | Declares the `mxgen` submodule (`https://github.com/wzli/mxgen`). |
| `mxgen/` | Git submodule providing X-macro struct definitions, serialization, and JSON formatting. |

## Related Repositories

- [`wzli/mxgen`](https://github.com/wzli/mxgen) — Minimal C macros for basic serialization and string conversion to JSON and CSV format (submodule dependency).
- [`wzli/SlabRobot`](https://github.com/wzli/SlabRobot) — Robotics project that also uses `wzli/mxgen` as a submodule.
