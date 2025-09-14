#include <components/system.h>
#include <os/os.h>
#include <os/mem.h>
#include <os/str.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>

#include "bluetooth_config.h"

#include "bta_a2dp_sink.h"

#include "components/bluetooth/bk_dm_bluetooth_types.h"
#include "components/bluetooth/bk_dm_bt_types.h"
#include "components/bluetooth/bk_dm_bt.h"
#include "components/bluetooth/bk_dm_a2dp.h"
#include "components/bluetooth/bk_dm_gap_bt.h"

#include <driver/sbc_types.h>

#include <driver/sbc.h>
#include <components/bk_ring_buffer_node.h>
#include "components/bluetooth/bk_dm_avrcp.h"
#include "bluetooth_storage.h"
#if CONFIG_WIFI_COEX_SCHEME
#include "bk_coex_ext.h"
#endif
#include "bta_manager.h"

#include <components/asdf/audio_pipeline/audio_pipeline.h>
#include <components/asdf/audio_pipeline/audio_mem.h>
#include <components/asdf/audio_streams/raw_stream.h>
#include <components/asdf/audio_streams/onboard_speaker_stream.h>
#include "bk_gpio.h"

#include "bta_event.h"

#include "bta_auracast.h"

#include "modules/aacdec.h"

#include "bta_avrcp_ct.h"
#include "bta_audio.h"
#include "bk_aac_decoder.h"

#define TAG "a2dp_sink"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

#define CHECK_NULL(ptr) do {\
        if (ptr == NULL) {\
            LOGI("CHECK_NULL fail \n");\
            return;\
        }\
    } while(0)

typedef struct
{
    uint8_t remote_address[6];
    uint8_t audio_state;
    uint8_t connection_state;
} a2dp_sink_info_t;

bt_env_s s_bt_env;
#if CONFIG_WIFI_COEX_SCHEME
static coex_to_bt_func_p_t s_coex_to_bt_func = {0};
#endif

static a2dp_sink_info_t sink_info =
{
    .audio_state = BK_A2DP_AUDIO_STATE_SUSPEND,
    .connection_state = BK_A2DP_CONNECTION_STATE_DISCONNECTED,
};


static beken_semaphore_t s_bt_api_event_cb_sema = NULL;

static char *bta_get_connection_string_state(uint8_t state)
{
    switch (state)
    {
        case BK_A2DP_CONNECTION_STATE_DISCONNECTED:
            return "disconnected";
        case BK_A2DP_CONNECTION_STATE_CONNECTING:
            return "connecting";
        case BK_A2DP_CONNECTION_STATE_CONNECTED:
            return "connected";
        case BK_A2DP_CONNECTION_STATE_DISCONNECTING:
            return "disconnecting";
    }

    return "unknown";
}

static char *bta_get_audio_string_state(uint8_t state)
{
    switch (state)
    {
        case BK_A2DP_AUDIO_STATE_SUSPEND:
            return "suspend";
        case BK_A2DP_AUDIO_STATE_STARTED:
            return "started";
    }

    return "unknown";
}

uint8_t bta_a2dp_sink_get_audio_state(void)
{
    return sink_info.audio_state;
}


void bta_a2dp_sink_audio_state_change(uint8_t state)
{
    LOGI("a2dp sink audio state change: %s -> %s\n",
         bta_get_audio_string_state(sink_info.audio_state), bta_get_connection_string_state(state));
    sink_info.audio_state = state;
}

uint8_t bta_a2dp_sink_get_connection_state(void)
{
    return sink_info.connection_state;
}

void bta_a2dp_sink_get_remote_address(uint8_t *address)
{
    os_memcpy(address, sink_info.remote_address, 6);
}

void bta_a2dp_sink_connection_state_change(uint8_t state)
{
    LOGI("a2dp sink connection state change: %s -> %s\n",
         bta_get_connection_string_state(sink_info.connection_state), bta_get_connection_string_state(state));
    sink_info.connection_state = state;

    if (state == BK_A2DP_CONNECTION_STATE_DISCONNECTED)
    {
        os_memset(sink_info.remote_address, 0, 6);
    }
}


void bta_a2dp_sink_cb(bk_a2dp_cb_event_t event, bk_a2dp_cb_param_t *p_param)
{
    LOGI("%s event: %d\r\n", __func__, event);

    bk_a2dp_cb_param_t *a2dp = (bk_a2dp_cb_param_t *)(p_param);

    switch (event)
    {
        case BK_A2DP_PROF_STATE_EVT:
        {
            LOGI("a2dp prof init action %d status %d reason %d\r\n",
                 p_param->a2dp_prof_stat.action, p_param->a2dp_prof_stat.status, p_param->a2dp_prof_stat.reason);

            if (!p_param->a2dp_prof_stat.status)
            {
                if (s_bt_api_event_cb_sema)
                {
                    rtos_set_semaphore(&s_bt_api_event_cb_sema);
                }
            }
        }
        break;

        case BK_A2DP_CONNECTION_STATE_EVT:
        {
            uint8_t *bda = a2dp->conn_state.remote_bda;
            LOGI("A2DP connection state: %d, [%02x:%02x:%02x:%02x:%02x:%02x]\r\n",
                 a2dp->conn_state.state, bda[5], bda[4], bda[3], bda[2], bda[1], bda[0]);

            if (BK_A2DP_CONNECTION_STATE_DISCONNECTED == a2dp->conn_state.state)
            {
                if (BK_A2DP_AUDIO_STATE_STARTED == bta_a2dp_sink_get_audio_state())
                {
                    bta_a2dp_sink_audio_state_change(BK_A2DP_AUDIO_STATE_SUSPEND);
                    bta_audio_a2dp_stop();
                }
            }
            else if (BK_A2DP_CONNECTION_STATE_CONNECTED == a2dp->conn_state.state)
            {
                os_memcpy(sink_info.remote_address, bda, 6);
                bta_manager_set_connect_state(BT_STATE_PROFILE_CONNECTED);
                //bluetooth_storage_update_to_newest(bda);
                //bluetooth_storage_sync_to_flash();
                if (0 == bta_avrcp_get_connection_state())
                {
                    bta_avrcp_connect();
                }
            }

            bta_a2dp_sink_connection_state_change(a2dp->conn_state.state);
        }
        break;

        case BK_A2DP_AUDIO_STATE_EVT:
        {
            LOGI("A2DP audio state: %d\r\n", a2dp->audio_state.state);

            if (BK_A2DP_AUDIO_STATE_STARTED == a2dp->audio_state.state)
            {
                bta_a2dp_sink_audio_state_change(BK_A2DP_AUDIO_STATE_STARTED);
                bta_audio_set_speaker_gain_value(GET_VOLUME_GAIN(avrcp_ct_info.volume));
                bta_audio_a2dp_start();
            }
            else if ((BK_A2DP_AUDIO_STATE_SUSPEND == a2dp->audio_state.state) && (BK_A2DP_AUDIO_STATE_STARTED == bta_a2dp_sink_get_audio_state()))
            {
                bta_a2dp_sink_audio_state_change(BK_A2DP_AUDIO_STATE_SUSPEND);
                bta_audio_a2dp_stop();
            }
        }
        break;

        case BK_A2DP_AUDIO_CFG_EVT:
        {
            LOGD("%s, codec_id %d \r\n", __func__, a2dp->audio_cfg.mcc.type);
            bta_audio_a2dp_config(&a2dp->audio_cfg.mcc);
        }
        break;

        default:
            LOGW("Invalid A2DP event: %d\r\n", event);
            break;
    }
}

static void bta_gap_event_cb(bk_gap_bt_cb_event_t event, bk_bt_gap_cb_param_t *param)
{
    switch (event)
    {
        case BK_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT:
            break;

        case BK_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
            break;

        case BK_BT_GAP_AUTH_CMPL_EVT:
            break;

        case BK_BT_GAP_LINK_KEY_NOTIF_EVT:
        {
            avrcp_ct_info.volume = DEFAULT_A2DP_VOLUME;
            bluetooth_storage_save_volume(param->link_key_notif.bda, avrcp_ct_info.volume);
        }
        break;

        case BK_BT_GAP_LINK_KEY_REQ_EVT:
        {
        }
        break;

        default:
            break;
    }

}

void bt_wifi_state_updated(void)
{
    bta_event_send(BTA_EVT_A2DP_SINK_WIFI_STATE_UPDATE_MSG, 0, 0);
}

#if CONFIG_WIFI_COEX_SCHEME
void wifi_state_callback(uint8_t status_id, uint8_t status_info)
{
    if (COEX_WIFI_STAT_ID_SCANNING == status_id || COEX_WIFI_STAT_ID_CONNECTING == status_id)
    {
        if (status_info)
        {
            s_bt_env.wifi_state |= (1 << status_id);
        }
        else
        {
            s_bt_env.wifi_state &= ~(1 << status_id);
        }
        bt_wifi_state_updated();
    }
}

static void coex_regisiter_wifi_state(void)
{
    os_memset(&s_coex_to_bt_func, 0, sizeof(s_coex_to_bt_func));
    s_coex_to_bt_func.version = 0x01;
    s_coex_to_bt_func.inform_wifi_status = wifi_state_callback;

    coex_bt_if_init(&s_coex_to_bt_func);
}
#endif


static void bta_a2dp_connect(uint8_t *remote_addr)
{
    if (s_bt_env.wifi_state)
    {
        return;
    }
    bk_bt_a2dp_sink_connect(remote_addr);
}

static void bta_a2dp_stop_connect()
{
    if (rtos_is_oneshot_timer_init(&s_bt_env.avrcp_connect_tmr))
    {
        if (rtos_is_oneshot_timer_running(&s_bt_env.avrcp_connect_tmr))
        {
            rtos_stop_oneshot_timer(&s_bt_env.avrcp_connect_tmr);
        }
        rtos_deinit_oneshot_timer(&s_bt_env.avrcp_connect_tmr);
    }
}

void bta_a2dp_sink_disconnect(uint8_t *remote_addr)
{
    LOGI("%s\n", __func__);
    bk_bt_a2dp_sink_disconnect(remote_addr);
}

int bta_a2dp_sink_init_handler(void)
{
    int ret = 0;
    LOGI("%s\r\n", __func__);

    if (!s_bt_api_event_cb_sema)
    {
        ret = rtos_init_semaphore(&s_bt_api_event_cb_sema, 1);

        if (ret)
        {
            LOGI("%s sem init err %d\n", __func__, ret);
            return -1;
        }
    }

#if CONFIG_WIFI_COEX_SCHEME
    coex_regisiter_wifi_state();
#endif

    btm_callback_s btm_cb =
    {
        .gap_cb = bta_gap_event_cb,
        .start_connect_cb = bta_a2dp_connect,
        .stop_connect_cb = bta_a2dp_stop_connect,
    };

    bt_manager_register_callback(&btm_cb);

    bta_avrcp_ct_init();

    ret = bk_bt_a2dp_register_callback(bta_a2dp_sink_cb);
    if (ret)
    {
        LOGE("%s bk_bt_a2dp_register_callback err %d\n", __func__, ret);
        return -1;
    }

    ret = bk_bt_a2dp_sink_init(A2DP_AAC_SUPPORTED);

    if (ret)
    {
        LOGI("%s a2dp sink init err %d\n", __func__, ret);
        return -1;
    }

    ret = rtos_get_semaphore(&s_bt_api_event_cb_sema, 6 * 1000);

    if (ret)
    {
        LOGI("%s get sem for a2dp sink init err\n", __func__);
        return -1;
    }

    ret = bk_bt_a2dp_sink_register_data_callback(&bta_audio_a2dp_sink_data_send);

    if (ret)
    {
        LOGE("%s bk_bt_a2dp_sink_register_data_callback err %d\n", __func__,  ret);
        return -1;
    }

    uint8_t recon_addr[6];
    if ((bluetooth_storage_get_newest_linkkey_info(recon_addr, NULL)) < 0)
    {
        bt_manager_set_mode(BT_MNG_MODE_PAIRING);
    }
    else
    {
        bluetooth_storage_find_volume_by_addr(recon_addr, &avrcp_ct_info.volume);
        LOGI("initial volume %d \r\n", avrcp_ct_info.volume);
        //bt_manager_start_reconnect(recon_addr, 1);
    }

    return 0;
}

void bta_a2dp_sink_event_dispather(uint32_t event, uint32_t param, uint32_t extra)
{
    switch (event)
    {
        case BTA_EVT_A2DP_SINK_INIT:
        {
            bta_a2dp_sink_init_handler();
        }
        break;

        case BTA_EVT_A2DP_SINK_WIFI_STATE_UPDATE_MSG:
        {
            LOGI("BT_AUDIO_WIFI_STATE_UPDATE_MSG \r\n");
            uint8_t reconn_addr[8] = {0};
            bt_manager_get_reconnect_device(reconn_addr);
            if (0 == s_bt_env.wifi_state && BT_STATE_WAIT_FOR_RECONNECT == bt_manager_get_connect_state())
            {
                bt_manager_start_reconnect(reconn_addr, 1);
            }

            if (s_bt_env.wifi_state && BT_STATE_RECONNECTING == bt_manager_get_connect_state())
            {
                bk_bt_gap_create_conn_cancel(reconn_addr);
            }
        }
        break;
    }
}

int bta_a2dp_sink_init(void)
{
    return bta_event_send(BTA_EVT_A2DP_SINK_INIT, 0, 0);
}
