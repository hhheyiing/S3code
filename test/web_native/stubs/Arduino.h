#pragma once
#include "../../ganzi_native/stubs/Arduino.h"
#include <cstring>
struct FakeQueue { size_t capacity,itemSize; std::deque<std::vector<uint8_t>> data; };
using QueueHandle_t=FakeQueue*;
#define pdPASS 1
inline QueueHandle_t xQueueCreate(size_t n,size_t bytes){return new FakeQueue{n,bytes,{}};}
inline int xQueueSend(QueueHandle_t q,const void* value,unsigned){if(q->data.size()==q->capacity)return 0;const auto p=static_cast<const uint8_t*>(value);q->data.emplace_back(p,p+q->itemSize);return 1;}
inline int xQueueReceive(QueueHandle_t q,void* value,unsigned){if(q->data.empty())return 0;memcpy(value,q->data.front().data(),q->itemSize);q->data.pop_front();return 1;}
inline size_t strlcpy(char* target,const char* source,size_t size){size_t n=strlen(source);if(size){memcpy(target,source,n<size-1?n:size-1);target[n<size-1?n:size-1]=0;}return n;}
