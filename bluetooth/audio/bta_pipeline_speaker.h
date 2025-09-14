#pragma once

#include <components/bk_ring_buffer_node.h>
#include <components/bk_ring_buffer_octets.h>
#include <components/bluetooth/bk_dm_a2dp_types.h>
#include <components/bluetooth/bk_dm_bap_types.h>
#include <components/bluetooth/bk_assigned_numbers.h>
#include <modules/lc3_codec.h>
#include <modules/aacdec.h>
#include <modules/src.h>
#include <bk_aac_decoder.h>
#include <driver/sbc.h>

int bta_speaker_init(uint32_t buffer_length, uint32_t sdu_length, uint32_t sample_rate, uint8_t channels);
int bta_speaker_deinit(void);

void bta_speaker_schedule(uint32_t event);

int bta_speaker_task_init(void);
int bta_speaker_task_deinit(void);

void bta_speaker_set_gain_value(uint8_t gain);
bk_err_t bta_speaker_set_gain(uint8_t gain);
uint8_t bta_speaker_is_running(void);

int bta_speaker_encoded_data_send(uint8_t format, uint8_t *data, uint16_t length, void *context);

