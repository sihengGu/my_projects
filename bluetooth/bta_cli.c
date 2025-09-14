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
#include "cli.h"

#include "bluetooth_storage.h"
#include "bluetooth_app.h"
#include "bta_manager.h"
#include "bluetooth_config.h"
#include "bta_event.h"
#include "bta_cli.h"
#include "bta_a2dp_sink.h"
#include "bta_auracast.h"
#include "bta_audio.h"


#define TAG "bta_cli"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)


static uint8_t get_char_from_str(uint8_t value)
{
    if (value >= '0' && value <= '9')
    {
        return value - '0';
    }

    if (value >= 'a' && value <= 'f')
    {
        return value - 'a' + 10;
    }

    if (value >= 'A' && value <= 'F')
    {
        return value - 'A' + 10;
    }

    return 0;
}

void bta_cli_sink_scan_result_callback(bk_bap_source_announce_data_t *bk_bap_source_announce_data)
{


}


static void cmd_auracast(char *pcWriteBuffer, int xWriteBufferLen, int argc, char **argv)
{
    if (os_strcmp(argv[1], "client") == 0 && argc >= 3)
    {
        if (os_strcmp(argv[2], "scan_start") == 0)
        {
            bta_auracast_scan_cfg_t cfg;
            cfg.result_cb = bta_cli_sink_scan_result_callback;
            cfg.stop_cb = NULL;

            bta_auracast_boradcast_scan_start(&cfg);
        }
        if (os_strcmp(argv[2], "scan_stop") == 0)
        {
            bta_auracast_boradcast_scan_stop();
        }
        else if (os_strcmp(argv[2], "associate") == 0)
        {
            //bta_auracast_boradcast_associate();
        }
        else if (os_strcmp(argv[2], "dissociate") == 0)
        {
            bta_auracast_boradcast_dissociate();
        }
        else if (os_strcmp(argv[2], "enable") == 0)
        {
            bta_auracast_boradcast_enable();
        }
        else if (os_strcmp(argv[2], "disable") == 0)
        {
            bta_auracast_boradcast_disable();
        }
    }
    else if (os_strcmp(argv[1], "server") == 0 && argc >= 3)
    {
        if (os_strcmp(argv[2], "announcement") == 0)
        {
            bta_auracast_boradcast_setup_announcement();
        }
        else if (os_strcmp(argv[2], "start") == 0)
        {
            bta_auracast_boradcast_start();
        }
        else if (os_strcmp(argv[2], "dummy") == 0)
        {
            bta_auracast_lc3_dummy();
        }
    }
    else if (os_strcmp(argv[1], "pairing") == 0)
    {
        //bk_bt_gap_set_visibility(BK_BT_CONNECTABLE, BK_BT_DISCOVERABLE);
        bluetooth_app_pairing();
    }
    else if (os_strcmp(argv[1], "broadcast") == 0)
    {
        bluetooth_app_broadcast();
    }
    else if (os_strcmp(argv[1], "volume") == 0 && argc >= 3)
    {
        uint32_t volume = strtoul(argv[2], NULL, 10);
        bluetooth_app_abs_volume(volume & 0xFF);
    }
    else if (os_strcmp(argv[1], "+") == 0)
    {
        bluetooth_app_volume_up();
    }
    else if (os_strcmp(argv[1], "-") == 0)
    {
        bluetooth_app_volume_down();
    }
    else if (os_strcmp(argv[1], "play") == 0)
    {
        bluetooth_app_play();
    }
    else if (os_strcmp(argv[1], "on") == 0)
    {
        bluetooth_app_on();
    }
    else if (os_strcmp(argv[1], "off") == 0)
    {
        bluetooth_app_off();
    }
    else if (os_strcmp(argv[1], "address") == 0)
    {
        uint8_t address[6] = {0};

        bluetooth_gat_address(address);
        LOGI("local addresse: %02X:%02X:%02X:%02X:%02X:%02X\n",
             address[0], address[1], address[2],
             address[3], address[4], address[5]);

    }
    else if (os_strcmp(argv[1], "name") == 0 && argc >= 3)
    {
        char name[50] = {0};

        memcpy(name, argv[2], strlen(argv[2]) > 50 ? 49 : strlen(argv[2]));

        LOGI("set name %s\n", name);

        bluetooth_set_name(name);
    }
    else if (os_strcmp(argv[1], "white_list") == 0)
    {
        int length = strlen(argv[2]);
        char *ptr = (char *)argv[2];
        uint8_t address[6];

        if (length != 17)
        {
            LOGI("incorrect input: %s, %d, should be: XX:XX:XX:XX:XX:XX\n", argv[2], length);
            return;
        }

        LOGI("correct input: %s, %d\n", argv[2], length);


        address[5] = (get_char_from_str(ptr[0]) << 4) | get_char_from_str(ptr[1]);
        address[4] = (get_char_from_str(ptr[3]) << 4) | get_char_from_str(ptr[4]);
        address[3] = (get_char_from_str(ptr[6]) << 4) | get_char_from_str(ptr[7]);
        address[2] = (get_char_from_str(ptr[9]) << 4) | get_char_from_str(ptr[10]);
        address[1] = (get_char_from_str(ptr[12]) << 4) | get_char_from_str(ptr[13]);
        address[0] = (get_char_from_str(ptr[15]) << 4) | get_char_from_str(ptr[16]);

        bta_manager_set_white_list(address);
    }

}


static const struct cli_command s_bluetooth_app_commands[] =
{
    {"auracast", "see -h", cmd_auracast},
};

void bta_cli_init(void)
{
    cli_register_commands(s_bluetooth_app_commands, sizeof(s_bluetooth_app_commands) / sizeof(s_bluetooth_app_commands[0]));
}
