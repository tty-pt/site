#ifndef CHAT_TYPES_H
#define CHAT_TYPES_H

#include <stddef.h>
#include <stdint.h>

#define CHAT_MAX_MSGS 32
#define CHAT_CONTENT_MAX 4096

typedef struct {
	char role[16];   /* "user" or "assistant" */
	char content[CHAT_CONTENT_MAX];
} chat_msg_t;

typedef struct {
	char model[64];
	char status[64];
	int  webgpu_available;
	int  cached;
	int  percent;
	int  streaming;
	size_t msg_count;
	chat_msg_t msgs[CHAT_MAX_MSGS];
	char current_response[CHAT_CONTENT_MAX];
} chat_state_t;

#endif /* CHAT_TYPES_H */
