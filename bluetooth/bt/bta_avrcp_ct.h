/**
 * @file a2dp_sink_demo.h
 *
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "components/bluetooth/bk_dm_avrcp_types.h"

#define INVALID_KEY (0xFF)


typedef struct
{
    uint8_t key;
    uint8_t connection_state;
    uint8_t volume;
    uint8_t play_state;
    beken2_timer_t timer;
} avrcp_ct_info_t;

extern avrcp_ct_info_t avrcp_ct_info;

int bta_avrcp_ct_init(void);
void bta_avrcp_connect(void);
void bta_avrcp_ct_play(void);
void bta_avrcp_ct_pause(void);
uint8_t bta_avrcp_get_play_state(void);
uint8_t bta_avrcp_get_connection_state(void);

void bta_avrcp_ct_play(void);
void bta_avrcp_ct_pause(void);
void bta_avrcp_ct_next(void);
void bta_avrcp_ct_prev(void);
void bta_avrcp_ct_rewind(uint32_t ms);
void bta_avrcp_ct_fast_forward(uint32_t ms);
void bta_avrcp_ct_vol_up(void);
void bta_avrcp_ct_vol_down(void);


#ifdef __cplusplus
} /* extern "C" */
#endif
