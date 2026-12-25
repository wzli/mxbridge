#pragma once
#include "mxgen.h"
#include "pubsub.h"

typedef enum {
    BRIDGE_SUCCESS = 0,
    BRIDGE_SAME_SRC_DST = -1,
    BRIDGE_INVALID_FRAME_LENGTH = -2,
    BRIDGE_UNKNOWN_MESSAGE_ID = -3,
    BRIDGE_MESSAGE_LENGTH_MISMATCH = -4,
} BridgeError;

typedef int (*FrameHandler)(const void* frame, int len, void* context);

typedef struct {
    FrameHandler frame_handler;
    void* context;
} FrameEndpoint;

int bridge_receive_frame(const void* frame, int len, void* context);

static inline int bridge_subscribe_endpoint(MessageSubscriber* subscribers, int max_subs,
        MessageHandler bridge_send, FrameEndpoint* endpoints, FrameHandler handler,
        void* context) {
    int len = pubsub_get_len(subscribers);
    if (len < 0 || len >= max_subs) {
        return -1;
    }
    int slot = -1;
    for (int j = 0; j < max_subs; ++j) {
        int in_use = 0;
        for (int i = 1; i <= len; ++i) {
            if (subscribers[i].message_handler == bridge_send &&
                    subscribers[i].context == &endpoints[j]) {
                in_use = 1;
                break;
            }
        }
        if (!in_use) {
            slot = j;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }
    endpoints[slot].frame_handler = handler;
    endpoints[slot].context = context;
    return message_subscribe(subscribers, max_subs, bridge_send, &endpoints[slot]);
}

#define MESSAGE_ID_SIZE 2

// consolidated declaration generation
#define GEN_BRIDGE_DECLARATION(BRIDGE_MESSAGES) \
    GEN_BRIDGE_MESSAGE_IDS(BRIDGE_MESSAGES)     \
    BRIDGE_MESSAGES(GEN_BRIDGE_SUBSCRIBER_DECL) \
    BRIDGE_MESSAGES(GEN_BRIDGE_SEND_DECL)

// consolidated implementation generation
#define GEN_BRIDGE_IMPLEMENTATION(BRIDGE_MESSAGES) \
    BRIDGE_MESSAGES(GEN_BRIDGE_SUBSCRIBER_IMPL)    \
    BRIDGE_MESSAGES(GEN_BRIDGE_SEND_IMPL)          \
    GEN_BRIDGE_RECEIVE_IMPL(BRIDGE_MESSAGES)

// subscribe frame endpoint to message broadcasts
#define BRIDGE_SUBSCRIBE_ENDPOINT(TYPE, HANDLER, CTX) \
    TYPE##_subscribe_endpoint((HANDLER), (CTX))

// macros below are used internally

// generate message ids
#define GEN_BRIDGE_MESSAGE_IDS_FIELD(TYPE, MAX_SUBS) TYPE##_ID,
#define GEN_BRIDGE_MESSAGE_IDS(BRIDGE_MESSAGES) \
    typedef enum { BRIDGE_MESSAGES(GEN_BRIDGE_MESSAGE_IDS_FIELD) N_MESSAGE_IDS } MessageId;

// generate declaration of message subscriber queues
#define GEN_BRIDGE_SUBSCRIBER_DECL(TYPE, MAX_SUBS)               \
    enum { TYPE##_MAX_SUBS = (MAX_SUBS) };                       \
    extern MessageSubscriber TYPE##_subscribers[(MAX_SUBS) + 1]; \
    int TYPE##_subscribe_endpoint(FrameHandler handler, void* context);

// generate declaration of send functions
#define GEN_BRIDGE_SEND_DECL(TYPE, MAX_SUBS) \
    int TYPE##_bridge_send(const void* message, const void* src_ctx, void* frame_endpoint);

// generate definition of message subscriber queues
#define GEN_BRIDGE_SUBSCRIBER_IMPL(TYPE, MAX_SUBS)                                \
    MessageSubscriber TYPE##_subscribers[(MAX_SUBS) + 1];                         \
    static FrameEndpoint TYPE##_endpoints[(MAX_SUBS) > 0 ? (MAX_SUBS) : 1];       \
    int TYPE##_subscribe_endpoint(FrameHandler handler, void* context) {          \
        return bridge_subscribe_endpoint(TYPE##_subscribers, (MAX_SUBS),          \
                TYPE##_bridge_send, TYPE##_endpoints, handler, context);          \
    }

// generate implementation of send functions
#define GEN_BRIDGE_SEND_IMPL(TYPE, MAX_SUBS)                                 \
    int TYPE##_bridge_send(                                                  \
            const void* message, const void* src_ctx, void* frame_endpoint) {\
        const TYPE* msg = message;                                           \
        FrameEndpoint* dst = frame_endpoint;                                 \
        if (src_ctx == dst->context) {                                       \
            return BRIDGE_SAME_SRC_DST;                                      \
        }                                                                    \
        uint8_t buf[sizeof(TYPE) + MESSAGE_ID_SIZE];                         \
        uint16_t id = TYPE##_ID;                                             \
        uint16_t_serialize(&id, buf);                                        \
        int len = TYPE##_serialize(msg, buf + MESSAGE_ID_SIZE);              \
        return dst->frame_handler(buf, len + MESSAGE_ID_SIZE, dst->context); \
    }

// generate implementation of receive function
#define GEN_BRIDGE_RECEIVE_IMPL_FIELD(TYPE, MAX_SUBS)                       \
    case TYPE##_ID: {                                                       \
        TYPE msg;                                                           \
        memset(&msg, 0, sizeof(msg));                                       \
        uint8_t tmp[sizeof(TYPE)];                                          \
        int expected_len = TYPE##_serialize(&msg, tmp);                     \
        if (len - MESSAGE_ID_SIZE != expected_len) {                        \
            return BRIDGE_MESSAGE_LENGTH_MISMATCH;                          \
        }                                                                   \
        TYPE##_deserialize(&msg, (const uint8_t*) frame + MESSAGE_ID_SIZE); \
        return message_publish(TYPE##_subscribers, &msg, context);          \
    }

#define GEN_BRIDGE_RECEIVE_IMPL(BRIDGE_MESSAGES)                          \
    int bridge_receive_frame(const void* frame, int len, void* context) { \
        if (len < MESSAGE_ID_SIZE) {                                      \
            return BRIDGE_INVALID_FRAME_LENGTH;                           \
        }                                                                 \
        uint16_t id;                                                      \
        uint16_t_deserialize(&id, (const uint8_t*) frame);                \
        switch (id) {                                                     \
            BRIDGE_MESSAGES(GEN_BRIDGE_RECEIVE_IMPL_FIELD)                \
            default:                                                      \
                return BRIDGE_UNKNOWN_MESSAGE_ID;                         \
        }                                                                 \
        return BRIDGE_SUCCESS;                                            \
    }
