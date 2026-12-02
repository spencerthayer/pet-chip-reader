#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int32_t ProtocolId;
typedef struct ProtocolDict ProtocolDict;
#define PROTOCOL_NO (-1)
size_t protocol_dict_get_data_size(ProtocolDict* dict, size_t protocol);
uint32_t protocol_dict_get_validate_count(ProtocolDict* dict, size_t protocol);
void protocol_dict_get_data(ProtocolDict* dict, size_t protocol, uint8_t* data, size_t size);
void protocol_dict_decoders_start(ProtocolDict* dict);
ProtocolId protocol_dict_decoders_feed_by_id(ProtocolDict* dict, size_t protocol, bool level, uint32_t duration);
