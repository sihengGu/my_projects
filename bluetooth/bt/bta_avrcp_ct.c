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

#include "bta_audio.h"
#include "bta_avrcp_ct.h"

#define TAG "bta_avrcp"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

static uint16_t s_tg_current_registered_noti;
uint8_t avrcp_remote_bda[6] = {0};
extern bt_env_s s_bt_env;

avrcp_ct_info_t  avrcp_ct_info =
{
    .key = INVALID_KEY,
    .connection_state = 0,
    .volume = DEFAULT_A2DP_VOLUME,
};

void bta_avrcp_connect_timer_hdl(void *param, unsigned int ulparam)
{
    rtos_deinit_oneshot_timer(&s_bt_env.avrcp_connect_tmr);
    if (0 == bta_avrcp_get_connection_state())
    {
        bk_bt_avrcp_connect(bt_manager_get_connected_device());
    }
}

int32_t bta_avrcp_ct_get_attr(uint32_t attr)
{
    uint32_t media_attr_id_mask = (1 << BK_AVRCP_MEDIA_ATTR_ID_TITLE);

    if (attr)
    {
        media_attr_id_mask = (1 << attr);
    }

    return bk_bt_avrcp_ct_send_get_elem_attribute_cmd(avrcp_remote_bda, media_attr_id_mask);
}


void bta_avrcp_connect(void)
{
    if (!rtos_is_oneshot_timer_init(&s_bt_env.avrcp_connect_tmr))
    {
        rtos_init_oneshot_timer(&s_bt_env.avrcp_connect_tmr, 300, (timer_2handler_t)bta_avrcp_connect_timer_hdl, NULL, 0);
        rtos_start_oneshot_timer(&s_bt_env.avrcp_connect_tmr);
    }
}

uint8_t bta_avrcp_get_play_state(void)
{
    return avrcp_ct_info.play_state;
}

uint8_t bta_avrcp_get_connection_state(void)
{
    return avrcp_ct_info.connection_state;
}

void bta_varcp_ct_key_press(uint8_t key)
{
    if (avrcp_ct_info.key != INVALID_KEY)
    {
        LOGI("%s busy: 02%X\n", __func__, avrcp_ct_info.key);
        return;
    }

    avrcp_ct_info.key = key;
    bk_bt_avrcp_ct_send_passthrough_cmd(avrcp_remote_bda, key, BK_AVRCP_PT_CMD_STATE_PRESSED);
    rtos_start_oneshot_timer(&avrcp_ct_info.timer);
}

void bta_avrcp_ct_play(void)
{
    LOGI("%s\n", __func__);
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_PLAY);
}

void bta_avrcp_ct_pause(void)
{
    LOGI("%s\n", __func__);
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_PAUSE);
}

void bta_avrcp_ct_next(void)
{
    LOGI("%s\n", __func__);
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_FORWARD);
}

void bta_avrcp_ct_prev(void)
{
    LOGI("%s\n", __func__);
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_BACKWARD);
}

void bta_avrcp_ct_rewind(uint32_t ms)
{
    LOGI("%s\n", __func__);
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_REWIND);
}

static void bta_avrcp_button_release_callback(void *Larg, void *Rarg)
{
    if (avrcp_ct_info.key == INVALID_KEY)
    {
        LOGI("%s invalid: 02%X\n", __func__, avrcp_ct_info.key);
        return;
    }

    bk_bt_avrcp_ct_send_passthrough_cmd(avrcp_remote_bda, avrcp_ct_info.key, BK_AVRCP_PT_CMD_STATE_RELEASED);
    avrcp_ct_info.key = INVALID_KEY;
}


void bta_avrcp_ct_fast_forward(uint32_t ms)
{
    bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_FAST_FORWARD);
}

void bta_avrcp_ct_vol_up(void)
{
    uint8_t new_volume = bta_audio_calc_volume(avrcp_ct_info.volume, true);

    //TODO?
    avrcp_ct_info.volume = new_volume;

    bta_audio_set_speaker_gain(GET_VOLUME_GAIN(avrcp_ct_info.volume));

    if (s_tg_current_registered_noti &= (1 << BK_AVRCP_RN_VOLUME_CHANGE))
    {
        bk_avrcp_rn_param_t cmd;
        int ret = 0;

        os_memset(&cmd, 0, sizeof(cmd));

        cmd.volume = avrcp_ct_info.volume;

        ret = bk_bt_avrcp_tg_send_rn_rsp(avrcp_remote_bda, BK_AVRCP_RN_VOLUME_CHANGE, BK_AVRCP_RN_RSP_CHANGED, &cmd);

        if (ret)
        {
            LOGE("%s send rn rsp err %d\n", __func__, ret);
        }

        bluetooth_storage_save_volume(bt_manager_get_connected_device(), avrcp_ct_info.volume);
    }
    else
    {
        bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_VOL_UP);
    }

    LOGI("vol_up, vol:%d\r\n", avrcp_ct_info.volume);
}

void bta_avrcp_ct_vol_down(void)
{
    uint8_t new_volume = bta_audio_calc_volume(avrcp_ct_info.volume, false);

    //TODO?
    avrcp_ct_info.volume = new_volume;

    bta_audio_set_speaker_gain(GET_VOLUME_GAIN(avrcp_ct_info.volume));

    if (s_tg_current_registered_noti &= (1 << BK_AVRCP_RN_VOLUME_CHANGE))
    {
        bk_avrcp_rn_param_t cmd;
        int ret = 0;

        os_memset(&cmd, 0, sizeof(cmd));

        cmd.volume = avrcp_ct_info.volume;

        ret = bk_bt_avrcp_tg_send_rn_rsp(avrcp_remote_bda, BK_AVRCP_RN_VOLUME_CHANGE, BK_AVRCP_RN_RSP_CHANGED, &cmd);

        if (ret)
        {
            LOGE("%s send rn rsp err %d\n", __func__, ret);
        }

        bluetooth_storage_save_volume(bt_manager_get_connected_device(), avrcp_ct_info.volume);
    }
    else
    {
        bta_varcp_ct_key_press(BK_AVRCP_PT_CMD_VOL_DOWN);
    }

    LOGI("vol_down, vol:%d\r\n", avrcp_ct_info.volume);
}

static void bta_avrcp_notify_evt_handler(uint8_t event_id, bk_avrcp_rn_param_t *event_parameter)
{
    switch (event_id)
    {
        /* when track status changed, this event comes */
        case BK_AVRCP_RN_PLAY_STATUS_CHANGE:
        {
            LOGI("Playback status changed: 0x%x\r\n", event_parameter->playback);
            avrcp_ct_info.play_state = event_parameter->playback;
            bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_PLAY_STATUS_CHANGE, 0);
        }
        break;

        case BK_AVRCP_RN_TRACK_CHANGE:
        {
            bta_avrcp_ct_get_attr(BK_AVRCP_MEDIA_ATTR_ID_TITLE);
            bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_TRACK_CHANGE, 0);
        }
        break;

        case BK_AVRCP_RN_PLAY_POS_CHANGED:
        {
            LOGI("play pos changed: %d ms\n", event_parameter->play_pos);
            bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_PLAY_POS_CHANGED, 1);
        }
        break;

        case BK_AVRCP_RN_AVAILABLE_PLAYERS_CHANGE:
        {
            LOGI("avaliable player changed\n");
            bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_AVAILABLE_PLAYERS_CHANGE, 0);
        }
        break;

        /* others */
        default:
            LOGW("unhandled event: %d\r\n", event_id);
            break;
    }
}

static void bta_avrcp_tg_cb(bk_avrcp_tg_cb_event_t event, bk_avrcp_tg_cb_param_t *param)
{
    int ret = 0;

    //LOGI("%s event: %d\n", __func__, event);

    switch (event)
    {
        case BK_AVRCP_TG_CONNECTION_STATE_EVT:
        {
            uint8_t status = param->conn_stat.connected;
            uint8_t *bda = param->conn_stat.remote_bda;
            LOGI("%s avrcp tg connection state: %d, [%02x:%02x:%02x:%02x:%02x:%02x]\n", __func__,
                 status, bda[5], bda[4], bda[3], bda[2], bda[1], bda[0]);

            if (!status)
            {
                s_tg_current_registered_noti = 0;
            }
        }
        break;

        case BK_AVRCP_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:
        {
            LOGI("%s recv abs vol %d %02x:%02x:%02x:%02x:%02x:%02x\n", __func__, param->set_abs_vol.volume,
                 param->set_abs_vol.remote_bda[5],
                 param->set_abs_vol.remote_bda[4],
                 param->set_abs_vol.remote_bda[3],
                 param->set_abs_vol.remote_bda[2],
                 param->set_abs_vol.remote_bda[1],
                 param->set_abs_vol.remote_bda[0]);

            avrcp_ct_info.volume = param->set_abs_vol.volume;

            bta_audio_set_speaker_gain(GET_VOLUME_GAIN(avrcp_ct_info.volume));

            bluetooth_storage_save_volume(bt_manager_get_connected_device(), avrcp_ct_info.volume);
        }
        break;

        case BK_AVRCP_TG_REGISTER_NOTIFICATION_EVT:
        {
            LOGI("%s recv reg evt 0x%x param %d %02x:%02x:%02x:%02x:%02x:%02x\n", __func__, param->reg_ntf.event_id, param->reg_ntf.event_parameter,
                 param->reg_ntf.remote_bda[5],
                 param->reg_ntf.remote_bda[4],
                 param->reg_ntf.remote_bda[3],
                 param->reg_ntf.remote_bda[2],
                 param->reg_ntf.remote_bda[1],
                 param->reg_ntf.remote_bda[0]);

            s_tg_current_registered_noti |= (1 << param->reg_ntf.event_id);

            bk_avrcp_rn_param_t cmd;

            os_memset(&cmd, 0, sizeof(cmd));

            switch (param->reg_ntf.event_id)
            {
                case BK_AVRCP_RN_VOLUME_CHANGE:
                    cmd.volume = avrcp_ct_info.volume;
                    break;

                default:
                    LOGW("%s unknow reg event 0x%x\n", __func__, param->reg_ntf.event_id);
                    goto error;
            }

            ret = bk_bt_avrcp_tg_send_rn_rsp(avrcp_remote_bda, param->reg_ntf.event_id, BK_AVRCP_RN_RSP_INTERIM, &cmd);

            if (ret)
            {
                LOGE("%s send rn rsp err %d\n", __func__, ret);
            }
        }
        break;

        default:
            LOGW("%s unknow event 0x%x\n", __func__, event);
            break;
    }

error:
    ;
}

static void bta_avrcp_ct_cb(bk_avrcp_ct_cb_event_t event, bk_avrcp_ct_cb_param_t *param)
{
    LOGI("%s event: %d\r\n", __func__, event);

    bk_avrcp_ct_cb_param_t *avrcp = (bk_avrcp_ct_cb_param_t *)(param);

    switch (event)
    {
        case BK_AVRCP_CT_CONNECTION_STATE_EVT:
        {
            uint8_t *bda = avrcp->conn_state.remote_bda;
            LOGI("AVRCP CT connection state: %d, [%02x:%02x:%02x:%02x:%02x:%02x]\r\n",
                 avrcp->conn_state.connected, bda[5], bda[4], bda[3], bda[2], bda[1], bda[0]);

            avrcp_ct_info.connection_state = avrcp->conn_state.connected;
            if (avrcp->conn_state.connected)
            {
                os_memcpy(avrcp_remote_bda, bda, 6);
                bk_bt_avrcp_ct_send_get_rn_capabilities_cmd(bda);
            }
            else
            {
                os_memset(avrcp_remote_bda, 0x0, sizeof(avrcp_remote_bda));
            }
        }
        break;

        case BK_AVRCP_CT_PASSTHROUGH_RSP_EVT:
        {
            struct avrcp_ct_psth_rsp_param *pm = (typeof(pm))param;

            LOGI("AVRCP psth rsp 0x%x op 0x%x release %d tl %d %02x:%02x:%02x:%02x:%02x:%02x\n",
                 pm->rsp_code,
                 pm->key_code,
                 pm->key_state,
                 pm->tl,
                 pm->remote_bda[5],
                 pm->remote_bda[4],
                 pm->remote_bda[3],
                 pm->remote_bda[2],
                 pm->remote_bda[1],
                 pm->remote_bda[0]);
        }
        break;

        case BK_AVRCP_CT_GET_RN_CAPABILITIES_RSP_EVT:
        {
            LOGI("AVRCP peer supported notification events 0x%x %02x:%02x:%02x:%02x:%02x:%02x\n", avrcp->get_rn_caps_rsp.evt_set.bits,
                 avrcp->get_rn_caps_rsp.remote_bda[5],
                 avrcp->get_rn_caps_rsp.remote_bda[4],
                 avrcp->get_rn_caps_rsp.remote_bda[3],
                 avrcp->get_rn_caps_rsp.remote_bda[2],
                 avrcp->get_rn_caps_rsp.remote_bda[1],
                 avrcp->get_rn_caps_rsp.remote_bda[0]);

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_PLAY_STATUS_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_PLAY_STATUS_CHANGE, 0);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_TRACK_CHANGE))
            {
                //bk_bt_app_avrcp_ct_get_attr(BK_AVRCP_MEDIA_ATTR_ID_TITLE);
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_TRACK_CHANGE, 0);
            }
#if 0
            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_PLAY_POS_CHANGED))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_PLAY_POS_CHANGED, 1);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_SYSTEM_STATUS_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_SYSTEM_STATUS_CHANGE, 0);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_APP_SETTING_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_APP_SETTING_CHANGE, 0);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_AVAILABLE_PLAYERS_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_AVAILABLE_PLAYERS_CHANGE, 0);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_ADDRESSED_PLAYER_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_ADDRESSED_PLAYER_CHANGE, 0);
            }

            if (avrcp->get_rn_caps_rsp.evt_set.bits & (0x01 << BK_AVRCP_RN_UIDS_CHANGE))
            {
                bk_bt_avrcp_ct_send_register_notification_cmd(avrcp_remote_bda, BK_AVRCP_RN_UIDS_CHANGE, 0);
            }
#endif
        }
        break;

        case BK_AVRCP_CT_CHANGE_NOTIFY_EVT:
        {
            LOGI("AVRCP event notification: %d %02x:%02x:%02x:%02x:%02x:%02x\n", avrcp->change_ntf.event_id,
                 avrcp->change_ntf.remote_bda[5],
                 avrcp->change_ntf.remote_bda[4],
                 avrcp->change_ntf.remote_bda[3],
                 avrcp->change_ntf.remote_bda[2],
                 avrcp->change_ntf.remote_bda[1],
                 avrcp->change_ntf.remote_bda[0]);

            bta_avrcp_notify_evt_handler(avrcp->change_ntf.event_id, &avrcp->change_ntf.event_parameter);
        }
        break;

        case BK_AVRCP_CT_GET_ELEM_ATTR_RSP_EVT:
        {
            struct avrcp_ct_elem_attr_rsp_param *pm = (typeof(pm))param;
            LOGI("%s get elem rsp status %d count %d %02x:%02x:%02x:%02x:%02x:%02x\n", __func__, pm->status, pm->attr_count,
                 pm->remote_bda[5],
                 pm->remote_bda[4],
                 pm->remote_bda[3],
                 pm->remote_bda[2],
                 pm->remote_bda[1],
                 pm->remote_bda[0]);

            for (uint32_t i = 0; i < pm->attr_count; ++i)
            {
                LOGI("%s get elem attr 0x%x charset 0x%x len %d\n", __func__, pm->attr_array[i].attr_id, pm->attr_array[i].attr_text_charset, pm->attr_array[i].attr_length);
            }
        }
        break;

        default:
            LOGW("Invalid AVRCP event: %d\r\n", event);
            break;
    }
}

int bta_avrcp_ct_init(void)
{
    int ret = 0;
    LOGI("%s\r\n", __func__);

    bk_avrcp_rn_evt_cap_mask_t tmp_cap = {0};
    bk_avrcp_rn_evt_cap_mask_t final_cap =
    {
        .bits = 0
        | (1 << BK_AVRCP_RN_VOLUME_CHANGE)
        ,
    };

    avrcp_ct_info.key = INVALID_KEY;
    rtos_init_oneshot_timer(&avrcp_ct_info.timer, 100, (timer_2handler_t)bta_avrcp_button_release_callback, 0, 0);

    bk_bt_avrcp_ct_init();
    bk_bt_avrcp_ct_register_callback(bta_avrcp_ct_cb);

    bk_bt_avrcp_tg_init();

    bk_bt_avrcp_tg_get_rn_evt_cap(BK_AVRCP_RN_CAP_API_METHOD_ALLOWED, &tmp_cap);

    final_cap.bits &= tmp_cap.bits;

    LOGI("%s set rn cap 0x%x\n", __func__, final_cap.bits);

    ret = bk_bt_avrcp_tg_set_rn_evt_cap(&final_cap);

    if (ret)
    {
        LOGE("%s set rn cap err %d\n", __func__, ret);
        return -1;
    }

    bk_bt_avrcp_tg_register_callback(bta_avrcp_tg_cb);

    return 0;
}

