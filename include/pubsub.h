#pragma once
#include <string.h>

typedef int (*MessageHandler)(const void* message, const void* src_ctx, void* dst_ctx);

typedef struct {
    MessageHandler message_handler;
    void* context;
} MessageSubscriber;

static inline int pubsub_get_len(const MessageSubscriber* subscribers) {
    int len;
    memcpy(&len, subscribers, sizeof(len));
    return len;
}

static inline void pubsub_set_len(MessageSubscriber* subscribers, int len) {
    memcpy(subscribers, &len, sizeof(len));
}

static inline int message_subscribe(
        MessageSubscriber* subscribers, int max_subs, MessageHandler handler, void* context) {
    int len = pubsub_get_len(subscribers);
    if (len < 0 || len >= max_subs) {
        return -1;
    }
    subscribers[++len] = (MessageSubscriber){handler, context};
    pubsub_set_len(subscribers, len);
    return len;
}

static inline int message_unsubscribe(
        MessageSubscriber* subscribers, MessageHandler handler, void* context) {
    int len = pubsub_get_len(subscribers);
    for (int i = 1; i <= len; ++i) {
        if (subscribers[i].message_handler == handler && subscribers[i].context == context) {
            subscribers[i] = subscribers[len];
            pubsub_set_len(subscribers, --len);
            return len;
        }
    }
    return -1;
}

static inline int message_publish(
        MessageSubscriber* subscribers, const void* message, const void* src_ctx) {
    int aggregate = 0;
    for (int i = pubsub_get_len(subscribers); i >= 1; --i) {
        if (i <= pubsub_get_len(subscribers)) {
            aggregate += subscribers[i].message_handler(message, src_ctx, subscribers[i].context);
        }
    }
    return aggregate;
}
