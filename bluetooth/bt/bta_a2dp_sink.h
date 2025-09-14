/**
 * @file a2dp_sink_demo.h
 *
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "components/bluetooth/bk_dm_a2dp_types.h"


typedef struct
{
    uint8_t wifi_state;
    beken2_timer_t avrcp_connect_tmr;
} bt_env_s;


#define A2DP_AAC_SUPPORTED  (0)

int bta_a2dp_sink_init(void);
int32_t bk_bt_app_avrcp_ct_get_attr(uint32_t attr);

uint8_t bta_a2dp_sink_get_connection_state(void);
void bta_a2dp_sink_get_remote_address(uint8_t *address);
void bta_a2dp_sink_disconnect(uint8_t *remote_addr);

uint8_t bta_a2dp_sink_get_audio_state(void);
uint8_t bta_a2dp_sink_get_connection_state(void);


#ifdef __cplusplus
} /* extern "C" */
#endif
