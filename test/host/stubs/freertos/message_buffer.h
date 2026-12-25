#pragma once
#include "FreeRTOS.h"
typedef void* MessageBufferHandle_t;
MessageBufferHandle_t xMessageBufferCreate(size_t);
size_t xMessageBufferSend(MessageBufferHandle_t, const void*, size_t, TickType_t);
size_t xMessageBufferReceive(MessageBufferHandle_t, void*, size_t, TickType_t);
BaseType_t xMessageBufferReset(MessageBufferHandle_t);
