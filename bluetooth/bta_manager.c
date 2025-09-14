#include <components/system.h>
#include <os/os.h>
#include <os/mem.h>
#include <os/str.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include "components/bluetooth/bk_dm_bluetooth_types.h"
#include "components/bluetooth/bk_dm_bt_types.h"
#include "components/bluetooth/bk_dm_bt.h"
#include "components/bluetooth/bk_dm_gap_bt.h"
#include "components/bluetooth/bk_dm_a2dp_types.h"


#include "bluetooth_storage.h"
#include "bta_manager.h"
#include "bluetooth_config.h"
#include "bta_event.h"
#include "bta_cli.h"
#include "bta_a2dp_sink.h"
#include "bta_auracast.h"
#include "bta_audio.h"
#include "bta_avrcp_ct.h"



#define TAG "bta_mana"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

#define LOCAL_NAME "soundbar"
#define MAX_PROFILE_NUM 10

#define SCAN_RESULT_MAX_COUNT       (8)
#define SCAN_RESULT_TIMEOUT         (5000)

enum
{
    BTM_POWER_STATUS_OFF,
    BTM_POWER_STATUS_OFFING,
    BTM_POWER_STATUS_ONING,
    BTM_POWER_STATUS_ON,
};

typedef struct
{
    uint8_t mode;
    uint8_t state;
    uint8_t connect_state;
    uint8_t manual_enter_pairing;
    beken2_timer_t recon_tmr;
    uint8_t peer_addr[6];
    uint8_t recon_addr[6];
} btm_env_s;

static btm_env_s btm_env = {0};
static btm_callback_s btm_cbs[MAX_PROFILE_NUM] = {0};

static bk_bap_source_announce_data_t *scan_result;
static beken2_timer_t scan_timer;
uint8_t remote_address[6] = {0};
uint8_t auracast_sink_white_list[6] = {0};


void bt_stop_reconnect_timeout_check(void)
{
    if (rtos_is_oneshot_timer_init(&btm_env.recon_tmr))
    {
        if (rtos_is_oneshot_timer_running(&btm_env.recon_tmr))
        {
            rtos_stop_oneshot_timer(&btm_env.recon_tmr);
        }
        rtos_deinit_oneshot_timer(&btm_env.recon_tmr);
    }

    for (uint8_t i = 0; i < MAX_PROFILE_NUM; i++)
    {
        if (btm_cbs[i].stop_connect_cb)
        {
            btm_cbs[i].stop_connect_cb();
        }
    }
}

static char *bt_manager_mode_2_str(uint8_t mode)
{
    switch (mode)
    {
        case BT_MNG_MODE_PAIRING:
            return "discoverable connectable";
        case BT_MNG_MODE_RECONNECTING:
            return "nondiscover nonconnectable";
        case BT_MNG_MODE_NONDISCOVERABLE:
            return "nondiscover nonconnectable";
        case BT_MNG_MODE_CONNECTABLE:
            return "nonediscover connectable";
    }
    return "unknow mode";
}


void bt_manager_set_mode(uint8_t mode)
{
    LOGI("bt mode: %s -> %s\n",
         bt_manager_mode_2_str(btm_env.mode),
         bt_manager_mode_2_str(mode));

    if (btm_env.mode == mode)
    {
        return;
    }

    switch (mode)
    {
        case BT_MNG_MODE_PAIRING:
            bk_bt_gap_set_visibility(BK_BT_CONNECTABLE, BK_BT_DISCOVERABLE);
            break;
        case BT_MNG_MODE_RECONNECTING:
            bk_bt_gap_set_visibility(BK_BT_NON_CONNECTABLE, BK_BT_NON_DISCOVERABLE);
            break;
        case BT_MNG_MODE_NONDISCOVERABLE:
            bk_bt_gap_set_visibility(BK_BT_NON_CONNECTABLE, BK_BT_NON_DISCOVERABLE);
            break;
        case BT_MNG_MODE_CONNECTABLE:
            bk_bt_gap_set_visibility(BK_BT_CONNECTABLE, BK_BT_NON_DISCOVERABLE);
            break;
        default:
            break;
    }

    btm_env.mode = mode;
}

void link_timeout_start_reconnect_timer_hdl(void *param, unsigned int ulparam)
{
    rtos_deinit_oneshot_timer(&btm_env.recon_tmr);

    for (int i = 0; i < MAX_PROFILE_NUM; i++)
    {
        if (btm_cbs[i].start_connect_cb)
        {
            btm_cbs[i].start_connect_cb(btm_env.recon_addr);
            if (btm_env.connect_state == BT_STATE_WAIT_FOR_RECONNECT)
            {
                return;
            }
        }
    }
    btm_env.connect_state = BT_STATE_RECONNECTING;
}

void bt_manager_start_reconnect(uint8_t *addr, uint8_t immediate)
{
    uint32_t time_ms = 200;

    btm_env.connect_state = BT_STATE_IDLE;

    os_memcpy(btm_env.recon_addr, addr, 6);
    bt_manager_set_mode(BT_MNG_MODE_RECONNECTING);

    if (!immediate)
    {
        time_ms = CONFIG_RECONN_INTERVAL;
    }

    if (!rtos_is_oneshot_timer_init(&btm_env.recon_tmr))
    {
        rtos_init_oneshot_timer(&btm_env.recon_tmr, time_ms, (timer_2handler_t)link_timeout_start_reconnect_timer_hdl, NULL, 0);
        rtos_start_oneshot_timer(&btm_env.recon_tmr);
    }

}

static void bt_clear_reconnect_info(void)
{
    os_memset(btm_env.recon_addr, 0, 6);
    btm_env.connect_state = BT_STATE_IDLE;
}


void gap_event_cb(bk_gap_bt_cb_event_t event, bk_bt_gap_cb_param_t *param)
{
    switch (event)
    {
        case BK_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT:
        {
            uint8_t *addr = param->acl_disconn_cmpl_stat.bda;
            LOGI("Disconnected from %x %x %x %x %x %x, reason 0x%02x state 0x%x\r\n", addr[5], addr[4], addr[3], addr[2], addr[1], addr[0], param->acl_disconn_cmpl_stat.reason, btm_env.connect_state);
            //bk_bt_gap_set_visibility(BK_BT_CONNECTABLE, BK_BT_DISCOVERABLE);

            if (btm_env.manual_enter_pairing)
            {
                bt_manager_set_mode(BT_MNG_MODE_PAIRING);
                btm_env.manual_enter_pairing = 0;
                break;
            }

//            if ((BK_BT_STATUS_REMOTE_USER_TERM_CON == param->acl_disconn_cmpl_stat.reason || BK_BT_STATUS_CON_TERM_BY_LOCAL_HOST == param->acl_disconn_cmpl_stat.reason)
//                && (BT_STATE_PROFILE_CONNECTED == btm_env.connect_state || BT_STATE_KEY_MISSING == btm_env.connect_state))
            if(1)
            {
                os_memset(btm_env.peer_addr, 0, 6);
                bt_clear_reconnect_info();
#if 1
                bluetooth_storage_sync_to_flash();
                LOGI("%s sync to flash done\n", __func__);
#endif
                if(btm_env.state == BTM_POWER_STATUS_ON)
                {
                    if (bluetooth_storage_find_linkkey_info_index(addr, NULL) < 0)
                    {
                        bt_manager_set_mode(BT_MNG_MODE_PAIRING);
                    }
                    else
                    {
                        bt_manager_set_mode(BT_MNG_MODE_CONNECTABLE);
                    }
                }
				else if(BTM_POWER_STATUS_OFFING == btm_env.state)
				{
				    btm_env.state = BTM_POWER_STATUS_OFF;
				}
            }
            else //if (BK_BT_STATUS_CON_TIMEOUT == cb->acl_disconn_cmpl_stat.reason)
            {
                bt_manager_start_reconnect(addr, 1);
            }
        }
        break;

        case BK_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
        {
            uint8_t *addr = param->acl_conn_cmpl_stat.bda;
            if (0 == param->acl_conn_cmpl_stat.stat)
            {
                LOGI("Connected to %02x:%02x:%02x:%02x:%02x:%02x\n", addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
                os_memcpy(btm_env.peer_addr, addr, 6);
                btm_env.connect_state = BT_STATE_LINK_CONNECTED;
                bt_manager_set_mode(BT_MNG_MODE_NONDISCOVERABLE);
            }
            else
            {
                LOGI("Connect the %02x:%02x:%02x:%02x:%02x:%02x Failed, status 0x%02x\n", addr[5], addr[4], addr[3], addr[2], addr[1], addr[0], param->acl_conn_cmpl_stat.stat);

                if (btm_env.manual_enter_pairing)
                {
                    bt_manager_set_mode(BT_MNG_MODE_PAIRING);
                    btm_env.manual_enter_pairing = 0;
                    break;
                }

                if ((BK_BT_STATUS_PAGE_TIMEOUT == param->acl_conn_cmpl_stat.stat || BK_BT_STATUS_CON_ALREADY_EXISTS == param->acl_conn_cmpl_stat.stat || BK_BT_STATUS_UNKNOWN_CONNECTION_ID == param->acl_conn_cmpl_stat.stat)
                    && (BT_STATE_RECONNECTING == btm_env.connect_state))
                {
                    bt_manager_start_reconnect(addr, 0);
                }
                else
                {
                    bt_clear_reconnect_info();
                    bt_manager_set_mode(BT_MNG_MODE_PAIRING);
                }
            }
        }
        break;

        case BK_BT_GAP_AUTH_CMPL_EVT:
        {
            uint8_t *addr = param->auth_cmpl.bda;
            if (0 == param->auth_cmpl.stat)
            {
                LOGI("(%02x:%02x:%02x:%02x:%02x:%02x)authentication success\n", addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
            }
            else
            {
                if (BK_BT_STATUS_PIN_MISSING == param->auth_cmpl.stat || BK_BT_STATUS_AUTH_FAILURE == param->auth_cmpl.stat)
                {
                    bluetooth_storage_del_linkkey_info(addr);
                    btm_env.connect_state = BT_STATE_KEY_MISSING;
                }
                LOGI("(%02x:%02x:%02x:%02x:%02x:%02x)authentication failed, status: 0x%02x\n", addr[5], addr[4], addr[3], addr[2], addr[1], addr[0], param->auth_cmpl.stat);
            }
        }
        break;

        case BK_BT_GAP_LINK_KEY_NOTIF_EVT:
        {
            LOGI("%s recv linkkey %02X:%02X:%02X:%02X:%02X:%02X\n", __func__,
                 param->link_key_notif.bda[5],
                 param->link_key_notif.bda[4],
                 param->link_key_notif.bda[3],
                 param->link_key_notif.bda[2],
                 param->link_key_notif.bda[1],
                 param->link_key_notif.bda[0]);
#if 1
            int ret = bluetooth_storage_save_linkkey_info(param->link_key_notif.bda, param->link_key_notif.link_key);
            // s_a2dp_vol = DEFAULT_A2DP_VOLUME;
            // bluetooth_storage_save_volume(param->link_key_notif.bda, s_a2dp_vol);

            if (ret <= 0)
            {
                LOGE("%s save link key fail %02X:%02X:%02X:%02X:%02X:%02X\n", __func__,
                     param->link_key_notif.bda[5],
                     param->link_key_notif.bda[4],
                     param->link_key_notif.bda[3],
                     param->link_key_notif.bda[2],
                     param->link_key_notif.bda[1],
                     param->link_key_notif.bda[0]);
            }
            else
            {
                bluetooth_storage_update_to_newest(param->link_key_notif.bda);
#if 1
                bluetooth_storage_sync_to_flash();
                LOGI("%s sync to flash done\n", __func__);
#endif
#endif
            }

        }
        break;

        case BK_BT_GAP_LINK_KEY_REQ_EVT:
        {
            uint8_t *addr = param->link_key_req.bda;
            bk_bt_linkkey_storage_t tmp;

            memset(&tmp, 0, sizeof(tmp));
            memcpy(tmp.addr, addr, sizeof(tmp.addr));

            int ret = bluetooth_storage_find_linkkey_info_index(addr, tmp.link_key);

            if (ret >= 0)
            {
                LOGI("%s found link key %02X:%02X:%02X:%02X:%02X:%02X\n", __func__,
                     addr[5],
                     addr[4],
                     addr[3],
                     addr[2],
                     addr[1],
                     addr[0]);

                bk_bt_gap_linkkey_reply(1, &tmp);
            }
            else
            {
                LOGI("%s not found link key in storage %02X:%02X:%02X:%02X:%02X:%02X\n", __func__,
                     addr[5],
                     addr[4],
                     addr[3],
                     addr[2],
                     addr[1],
                     addr[0]);

                memset(tmp.link_key, 0, sizeof(tmp.link_key));

                bk_bt_gap_linkkey_reply(0, &tmp);
            }
        }
        break;

        default:
            break;
    }

    for (int i = 0; i < MAX_PROFILE_NUM; i++)
    {
        if (btm_cbs[i].gap_cb != NULL)
        {
            btm_cbs[i].gap_cb(event, param);
        }
    }
}

int bt_manager_init()
{
    LOGI("%s\r\n", __func__);
    int ret = 0;
    ret = bluetooth_storage_init();

    if (ret)
    {
        LOGE("%s bluetooth_storage_init err %d\n", __func__, ret);
        return -1;
    }
    os_memset(&btm_env, 0, sizeof(btm_env_s));
    os_memset(&btm_cbs, 0, sizeof(btm_cbs));
    bk_bt_gap_register_callback(gap_event_cb);
    bk_bt_gap_set_device_class(COD_SOUNDBAR);
    uint8_t bt_mac[6];
    char local_name[30] = {0};
    bk_get_mac((uint8_t *)bt_mac, MAC_TYPE_BLUETOOTH);
    snprintf(local_name, 30, "%s_%02x%02x%02x", LOCAL_NAME, bt_mac[3], bt_mac[4], bt_mac[5]);
    bk_bt_gap_set_local_name((uint8_t *)local_name, os_strlen(local_name));

    bt_manager_set_mode(BT_MNG_MODE_NONDISCOVERABLE);

    bk_bt_gap_set_page_timeout(CONFIG_PAGE_TIMEOUT);
    bk_bt_gap_set_page_scan_activity(PAGE_SCAN_INTV, PAGE_SCAN_WIN);
    return 0;
}

int bt_manager_register_callback(btm_callback_s *cb)
{
    int i = 0;
    for (; i < MAX_PROFILE_NUM; i++)
    {
        if (
            btm_cbs[i].gap_cb == NULL
            && btm_cbs[i].start_connect_cb == NULL
            && btm_cbs[i].stop_connect_cb == NULL
        )
        {
            btm_cbs[i].gap_cb = cb->gap_cb;
            btm_cbs[i].start_connect_cb = cb->start_connect_cb;
            btm_cbs[i].stop_connect_cb = cb->stop_connect_cb;
            return i;
        }
    }
    LOGE("%s, callback max resource, reg fail !! \n", __func__);
    return MAX_PROFILE_NUM;
}

uint8_t bt_manager_get_connect_state()
{
    return btm_env.connect_state;
}



uint8_t *bt_manager_get_reconnect_device()
{
    return btm_env.recon_addr;
}

uint8_t *bt_manager_get_connected_device()
{
    return btm_env.peer_addr;
}

void bta_enter_pairing_mode_handle(void)
{
    if (AURACAST_STATE_TURNING_OFF == bta_auracast_get_state()
        && AURACAST_STATE_TURNING_ON == bta_auracast_get_state()
        && AURACAST_SCANNING == bta_auracast_get_scan_state())
    {
        LOGI("%s auracast busy state: %d %d\n",
             __func__,
             bta_auracast_get_state(),
             bta_auracast_get_scan_state());
        return;
    }


    bt_stop_reconnect_timeout_check();

    if (AURACAST_STATE_TURN_ON == bta_auracast_get_state())
    {
        if (AURACAST_ROLE_SOURCE == bta_auracast_get_role())
        {
            LOGI("%s server stop\n", __func__);
            bta_auracast_server_stop();
        }
        else if (AURACAST_ROLE_SINK == bta_auracast_get_role())
        {
            LOGI("%s client stop\n", __func__);
            os_memset(remote_address, 0, 6);
            bta_auracast_client_stop();
        }
    }

    if (bta_a2dp_sink_get_connection_state() == BK_A2DP_CONNECTION_STATE_CONNECTED)
    {
        uint8_t address[6];
        bta_a2dp_sink_get_remote_address(address);
        bta_a2dp_sink_disconnect(address);
        btm_env.manual_enter_pairing = 1;
    }
    else
    {
        bt_manager_set_mode(BT_MNG_MODE_PAIRING);
    }

    btm_env.connect_state = BT_STATE_IDLE;
}

static void bta_manager_auracast_scan_timeout(void *param, unsigned int ulparam)
{
    bta_event_send(BTA_EVT_MAN_SINK_BROADCAST_SCAN_COMPLETE_IND, 0, 0);
}

static void bta_manager_sink_scan_complete_handle(void)
{
    LOGI("%s\n", __func__);
    bk_bap_source_announce_data_t *result = NULL;

    for (int i = 0; i < SCAN_RESULT_MAX_COUNT; i++)
    {
        if (!bta_auracast_is_zero_address(scan_result[i].address))
        {
            if (result == NULL)
            {
                result = &scan_result[i];
                continue;
            }
            else
            {
                if (result->rssi > scan_result[i].rssi)
                {
                    result = &scan_result[0];
                }
            }
        }
    }

    if (result == NULL)
    {
        LOGE("%s not found device, continue scan\n", __func__);
        rtos_start_oneshot_timer(&scan_timer);
        return;
    }
    else
    {
        if (rtos_is_oneshot_timer_init(&scan_timer))
        {
            if (rtos_is_oneshot_timer_running(&scan_timer))
            {
                rtos_stop_oneshot_timer(&scan_timer);
            }

            rtos_deinit_oneshot_timer(&scan_timer);
        }
    }

    LOGI("play source: %02X:%02X:%02X:%02X:%02X:%02X Type: 0x%02X, %d\n",
         result->address[5],
         result->address[4],
         result->address[3],
         result->address[2],
         result->address[1],
         result->address[0],
         result->address_type,
         result->rssi);

    os_memcpy(remote_address, result->address, 6);
    bta_auracast_boradcast_associate(result);
}


static void bta_manager_auracast_scan_result_callback(bk_bap_source_announce_data_t *bk_bap_source_announce_data)
{
    uint8_t replace = true;
    int i;

    if (!bta_auracast_is_zero_address(auracast_sink_white_list))
    {
        if (!os_memcmp(auracast_sink_white_list, bk_bap_source_announce_data->address, sizeof(auracast_sink_white_list)))
        {
            os_memcpy(remote_address, auracast_sink_white_list, sizeof(auracast_sink_white_list));
			bta_auracast_boradcast_associate(bk_bap_source_announce_data);
        }
        return;
    }

    if (!bta_auracast_is_zero_address(remote_address)
        && !os_memcmp(remote_address, bk_bap_source_announce_data->address, sizeof(remote_address)))
    {
        bta_auracast_boradcast_associate(bk_bap_source_announce_data);
        return;
    }

    if (scan_result == NULL)
    {
        LOGE("scan_result is NULL\n");
        return;
    }

    for (i = 0; i < SCAN_RESULT_MAX_COUNT; i++)
    {
        if (!os_memcmp(scan_result[i].address, bk_bap_source_announce_data->address, 6))
        {
            if (bk_bap_source_announce_data->rssi < scan_result[i].rssi)
            {
                LOGI("update source: %02X:%02X:%02X:%02X:%02X:%02X Type: 0x%02X, %d -> %d\n",
                     bk_bap_source_announce_data->address[5],
                     bk_bap_source_announce_data->address[4],
                     bk_bap_source_announce_data->address[3],
                     bk_bap_source_announce_data->address[2],
                     bk_bap_source_announce_data->address[1],
                     bk_bap_source_announce_data->address[0],
                     bk_bap_source_announce_data->address_type,
                     scan_result[i].rssi,
                     bk_bap_source_announce_data->rssi);
                os_memcpy(&scan_result[i], bk_bap_source_announce_data, sizeof(bk_bap_source_announce_data_t));
                replace = false;
                break;
            }
        }

        if (bta_auracast_is_zero_address(scan_result[i].address))
        {
            os_memcpy(&scan_result[i], bk_bap_source_announce_data, sizeof(bk_bap_source_announce_data_t));
            replace = false;

            LOGI("found source: %02X:%02X:%02X:%02X:%02X:%02X Type: 0x%02X, %d\n",
                 bk_bap_source_announce_data->address[5],
                 bk_bap_source_announce_data->address[4],
                 bk_bap_source_announce_data->address[3],
                 bk_bap_source_announce_data->address[2],
                 bk_bap_source_announce_data->address[1],
                 bk_bap_source_announce_data->address[0],
                 bk_bap_source_announce_data->address_type,
                 bk_bap_source_announce_data->rssi);

            break;
        }
    }

    if (replace)
    {
        for (i = 0; i < SCAN_RESULT_MAX_COUNT; i++)
        {
            if (scan_result[i].rssi < bk_bap_source_announce_data->rssi)
            {
                os_memcpy(&scan_result[i], bk_bap_source_announce_data, sizeof(bk_bap_source_announce_data_t));

                LOGI("replace source: %02X:%02X:%02X:%02X:%02X:%02X Type: 0x%02X, %d\n",
                     bk_bap_source_announce_data->address[5],
                     bk_bap_source_announce_data->address[4],
                     bk_bap_source_announce_data->address[3],
                     bk_bap_source_announce_data->address[2],
                     bk_bap_source_announce_data->address[1],
                     bk_bap_source_announce_data->address[0],
                     bk_bap_source_announce_data->address_type,
                     bk_bap_source_announce_data->rssi);

                break;
            }
        }
    }

    if (!rtos_is_oneshot_timer_init(&scan_timer))
    {
        rtos_init_oneshot_timer(&scan_timer,
                                SCAN_RESULT_TIMEOUT,
                                (timer_2handler_t)bta_manager_auracast_scan_timeout, NULL, 0);
        rtos_start_oneshot_timer(&scan_timer);
    }
}

void bta_manager_auracast_scan_stop_callback(void *param)
{
    if (scan_result == NULL)
    {
        LOGE("%s memory error\n", __func__);
    }
    else
    {
        os_free(scan_result);
        scan_result = NULL;
    }

    if (rtos_is_oneshot_timer_init(&scan_timer))
    {
        if (rtos_is_oneshot_timer_running(&scan_timer))
        {
            rtos_stop_oneshot_timer(&scan_timer);
        }

        rtos_deinit_oneshot_timer(&scan_timer);
    }
}

void bta_manager_auracast_client_start(void)
{
    LOGI("%s client start\n", __func__);
    bta_auracast_scan_cfg_t cfg;

    if (scan_result != NULL)
    {
        LOGE("%s memory leak?\n", __func__);
    }
    else
    {
        scan_result = os_malloc(sizeof(bk_bap_source_announce_data_t) * SCAN_RESULT_MAX_COUNT);

        if (scan_result == NULL)
        {
            LOGE("%s maloc scan result buffer failed\n", __func__);
            return;
        }
    }

    os_memset(scan_result, 0, sizeof(bk_bap_source_announce_data_t) * SCAN_RESULT_MAX_COUNT);

    cfg.result_cb = bta_manager_auracast_scan_result_callback;
    cfg.stop_cb = bta_manager_auracast_scan_stop_callback;
    bta_auracast_boradcast_scan_start(&cfg);
}

void bta_manager_broadcast_handle(void)
{
    LOGI("%s status %d scan %d role %d audio %d\n", __func__, bta_auracast_get_state(), bta_auracast_get_scan_state(), bta_auracast_get_role(), bta_a2dp_sink_get_audio_state());

    if (AURACAST_STATE_TURNING_OFF == bta_auracast_get_state()
        && AURACAST_STATE_TURNING_ON == bta_auracast_get_state()
        && AURACAST_SCANNING == bta_auracast_get_scan_state())
    {
        LOGI("%s auracast busy state: %d %d\n",
             __func__,
             bta_auracast_get_state(),
             bta_auracast_get_scan_state());
        return;
    }

    if (AURACAST_STATE_TURN_OFF == bta_auracast_get_state())
    {
        if (btm_env.mode != BT_MNG_MODE_NONDISCOVERABLE)
        {
            bt_manager_set_mode(BT_MNG_MODE_NONDISCOVERABLE);
        }

        if (BK_A2DP_AUDIO_STATE_STARTED == bta_a2dp_sink_get_audio_state())
        {
            LOGI("%s auracast server start\n", __func__);
            bta_auracast_server_start();
        }
        else
        {
            LOGI("%s auracast client start\n", __func__);
            bta_manager_auracast_client_start();
        }
    }
    else if (AURACAST_STATE_TURN_ON == bta_auracast_get_state() || AURACAST_STATE_TURNING_ON == bta_auracast_get_state())
    {
        if (AURACAST_ROLE_SOURCE == bta_auracast_get_role())
        {
            LOGI("%s auracast server stop\n", __func__);
            bta_auracast_server_stop();
        }
        else if (AURACAST_ROLE_SINK == bta_auracast_get_role())
        {
            LOGI("%s auracast client stop\n", __func__);
            os_memset(remote_address, 0, 6);
            bta_auracast_client_stop();
        }
    }
}

void bta_manager_play_handle(void)
{
    LOGI("%s status %d role %d audio %d\n", __func__, bta_auracast_get_state(), bta_auracast_get_role(), bta_a2dp_sink_get_audio_state());

    if (0 == bta_avrcp_get_connection_state())
    {
        if (!bta_auracast_is_zero_address(remote_address))
        {
            if (AURACAST_STATE_TURNING_OFF == bta_auracast_get_state()
                && AURACAST_STATE_TURNING_ON == bta_auracast_get_state()
                && AURACAST_SCANNING == bta_auracast_get_scan_state())
            {
                LOGI("%s auracast busy state: %d %d\n",
                     __func__,
                     bta_auracast_get_state(),
                     bta_auracast_get_scan_state());
                return;
            }

            if (AURACAST_STATE_TURN_ON == bta_auracast_get_state())
            {
                LOGI("%s auracast sink play stop\n", __func__);
                bta_auracast_client_stop();
            }
            else if (AURACAST_STATE_TURN_OFF == bta_auracast_get_state())
            {
                LOGI("%s auracast sink play start\n", __func__);
                bta_manager_auracast_client_start();
            }
        }
    }
    else
    {
        if (BK_AVRCP_PLAYBACK_PLAYING == bta_avrcp_get_play_state())
        {
            bta_avrcp_ct_pause();
        }
        else
        {
            bta_avrcp_ct_play();
        }
    }
}

void bta_manager_turn_on_handle(void)
{
    bt_manager_set_mode(BT_MNG_MODE_CONNECTABLE);
    btm_env.state = BTM_POWER_STATUS_ON;
}

void bta_manager_turn_off_handle(void)
{
    if (AURACAST_STATE_TURNING_OFF == bta_auracast_get_state()
        && AURACAST_STATE_TURNING_ON == bta_auracast_get_state()
        && AURACAST_SCANNING == bta_auracast_get_scan_state())
    {
        LOGI("%s auracast busy state: %d %d\n",
             __func__,
             bta_auracast_get_state(),
             bta_auracast_get_scan_state());
        return;
    }

    bt_stop_reconnect_timeout_check();

    if (AURACAST_STATE_TURN_ON == bta_auracast_get_state())
    {
        if (AURACAST_ROLE_SOURCE == bta_auracast_get_role())
        {
            LOGI("%s server stop\n", __func__);
            bta_auracast_server_stop();
        }
        else if (AURACAST_ROLE_SINK == bta_auracast_get_role())
        {
            LOGI("%s client stop\n", __func__);
            os_memset(remote_address, 0, 6);
            bta_auracast_client_stop();
        }
    }

    if (bta_a2dp_sink_get_connection_state() == BK_A2DP_CONNECTION_STATE_CONNECTED)
    {
        uint8_t address[6];
        bta_a2dp_sink_get_remote_address(address);
        bta_a2dp_sink_disconnect(address);
        btm_env.state = BTM_POWER_STATUS_OFFING;
        bt_manager_set_mode(BT_MNG_MODE_NONDISCOVERABLE);
    }
    else
    {
        bt_manager_set_mode(BT_MNG_MODE_NONDISCOVERABLE);
        btm_env.state = BTM_POWER_STATUS_OFF;
    }

    btm_env.connect_state = BT_STATE_IDLE;


    os_memset(auracast_sink_white_list, 0, 6);
}

void bta_manager_volume_up_handle(void)
{
    if (0 == bta_avrcp_get_connection_state())
    {
        bta_audio_volume_up();
    }
    else
    {
        bta_avrcp_ct_vol_up();
    }
}

void bta_manager_volume_down_handle(void)
{
    if (0 == bta_avrcp_get_connection_state())
    {
        bta_audio_volume_down();
    }
    else
    {
        bta_avrcp_ct_vol_down();
    }
}


void bta_manager_event_dispather(uint32_t event, uint32_t param, uint32_t extra)
{
    switch (event)
    {
        case BTA_EVT_MAN_PAIRING:
        {
            bta_enter_pairing_mode_handle();
        }
        break;

        case BTA_EVT_MAN_BROADCAST:
        {
            bta_manager_broadcast_handle();
        }
        break;

        case BTA_EVT_MAN_PLAY:
        {
            bta_manager_play_handle();
        }
        break;

        case BTA_EVT_MAN_TURN_ON:
        {
            bta_manager_turn_on_handle();
        }
        break;

        case BTA_EVT_MAN_TURN_OFF:
        {
            bta_manager_turn_off_handle();
        }
        break;

        case BTA_EVT_MAN_VOLUME_UP:
        {
            bta_manager_volume_up_handle();
        }
        break;

        case BTA_EVT_MAN_VOLUME_DOWN:
        {
            bta_manager_volume_down_handle();
        }
        break;

        case BTA_EVT_MAN_SINK_BROADCAST_SCAN_COMPLETE_IND:
        {
            bta_manager_sink_scan_complete_handle();
        }
        break;


    }
}

void bta_manager_pairing_mode(void)
{
    if (btm_env.state == BTM_POWER_STATUS_OFF)
    {
        LOGI("%s bt not open\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_PAIRING, 0, 0);
}

void bta_manager_broadcast(void)
{
    if (btm_env.state == BTM_POWER_STATUS_OFF)
    {
        LOGI("%s bt not open\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_BROADCAST, 0, 0);
}

void bta_manager_play(void)
{
    if (btm_env.state == BTM_POWER_STATUS_OFF)
    {
        LOGI("%s bt not open\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_PLAY, 0, 0);
}

void bta_manager_on(void)
{
    if (btm_env.state == BTM_POWER_STATUS_ON)
    {
        LOGI("%s already opened\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_TURN_ON, 0, 0);
}

void bta_manager_off(void)
{
    if (btm_env.state != BTM_POWER_STATUS_ON)
    {
        LOGI("%s already closed\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_TURN_OFF, 0, 0);
}

void bta_manager_volume_up(void)
{
    if (btm_env.state == BTM_POWER_STATUS_OFF)
    {
        LOGI("%s bt not open\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_VOLUME_UP, 0, 0);
}

void bta_manager_volume_down(void)
{
    if (btm_env.state == BTM_POWER_STATUS_OFF)
    {
        LOGI("%s bt not open\n", __func__);
        return;
    }

    bta_event_send(BTA_EVT_MAN_VOLUME_DOWN, 0, 0);
}

uint8_t bta_manager_is_turn_on(void)
{
    return btm_env.state == BTM_POWER_STATUS_ON;
}

void bta_manager_get_address(uint8_t *address)
{
    bk_get_mac((uint8_t *)address, MAC_TYPE_BLUETOOTH);
}

void bta_manager_set_name(char *name)
{
    uint8_t bt_mac[6];
    char local_name[128] = {0};
    bk_get_mac((uint8_t *)bt_mac, MAC_TYPE_BLUETOOTH);
    snprintf(local_name, 30, "%s_%02x%02x%02x", name, bt_mac[3], bt_mac[4], bt_mac[5]);
    bk_bt_gap_set_local_name((uint8_t *)local_name, os_strlen(local_name));
}

void bta_manager_set_white_list(uint8_t *address)
{
    LOGI("set white list: %02X:%02X:%02X:%02X:%02X:%02X\n",
         address[5],
         address[4],
         address[3],
         address[2],
         address[1],
         address[0]);

    os_memcpy(auracast_sink_white_list, address, sizeof(auracast_sink_white_list));
}

uint8_t bta_manager_get_connect_state()
{
    return btm_env.connect_state;
}

void bta_manager_set_connect_state(uint8_t state)
{
    btm_env.connect_state = state;
}
