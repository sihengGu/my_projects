#include <components/system.h>
#include <os/os.h>
#include <os/mem.h>
#include <os/str.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <driver/timer.h>

#include <driver/uart.h>
#include "gpio_driver.h"

#include <components/bk_ring_buffer_node.h>


#include "bta_audio.h"

#include <components/asdf/audio_pipeline/audio_pipeline.h>
#include <components/asdf/audio_pipeline/audio_mem.h>
#include <components/asdf/audio_streams/raw_stream.h>
#include <components/asdf/audio_streams/onboard_speaker_stream.h>
#include "bluetooth_config.h"
#include "bta_event.h"

#include "FreeRTOS.h"
#include "event_groups.h"


#include "bta_a2dp_sink.h"
#include "bta_resample.h"
#include "bta_auracast.h"
#include "bta_pipeline_speaker.h"


#define TAG "bta_speaker"
#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

#define EVT_EXIT_IND                            (1 << 0)
#define SPE_EVT_DECODE_DATA_IND                     (1 << 11)

#define WAITTING_EVENTS  (      \
                                EVT_EXIT_IND                \
                                | SPE_EVT_DECODE_DATA_IND   \
                         )

typedef struct
{
    audio_pipeline_handle_t pipeline;
    audio_element_handle_t raw, device;
    audio_event_iface_handle_t play_evt;
    audio_event_iface_handle_t evt;
    EventGroupHandle_t event;
    beken_thread_t thread;
    uint8_t running;
    uint8_t gain;

    beken_mutex_t encoded_lock;
    LIST_HEADER_T encoded_list;

} bta_speaker_info_t;

bta_speaker_info_t speaker = {0};
extern bta_audio_info_t bta_audio_info;
extern bta_audio_config_t bta_audio_config;

static bool bta_speaker_state_check(void)
{
    audio_event_iface_msg_t msg;

    bk_err_t ret = audio_event_iface_listen(speaker.evt, &msg, 0);//portMAX_DELAY

    if (ret == BK_OK)
    {
        if (msg.source_type == AUDIO_ELEMENT_TYPE_ELEMENT
            && msg.cmd == AEL_MSG_CMD_REPORT_STATUS
            && (((int)msg.data == AEL_STATUS_STATE_STOPPED) || ((int)msg.data == AEL_STATUS_STATE_FINISHED)))
        {
            BK_LOGW(TAG, "[ * ] Stop event received \n");
            return false;
        }
    }

    return true;
}

int bta_speaker_init(uint32_t buffer_length, uint32_t sdu_length, uint32_t sample_rate, uint8_t channels)
{
    audio_pipeline_cfg_t play_pipeline_cfg = DEFAULT_AUDIO_PIPELINE_CONFIG();
    speaker.pipeline = audio_pipeline_init(&play_pipeline_cfg);
    //CHECK_NULL(play_pipeline);

    raw_stream_cfg_t raw_write_cfg = RAW_STREAM_CFG_DEFAULT();
    raw_write_cfg.type = AUDIO_STREAM_WRITER;
    speaker.raw = raw_stream_init(&raw_write_cfg);
    //CHECK_NULL(raw_write);

    onboard_speaker_stream_cfg_t onboard_speaker_cfg = ONBOARD_SPEAKER_STREAM_CFG_DEFAULT();
    onboard_speaker_cfg.samp_rate = sample_rate;
    onboard_speaker_cfg.chl_num = channels;
    onboard_speaker_cfg.spk_gain = speaker.gain;
    onboard_speaker_cfg.frame_size = sample_rate * 2 *channels * 20 / 1000;
    speaker.device = onboard_speaker_stream_init(&onboard_speaker_cfg);
    //CHECK_NULL(onboard_speaker);

    audio_event_iface_cfg_t evt_cfg = AUDIO_EVENT_IFACE_DEFAULT_CFG();
    speaker.play_evt = audio_event_iface_init(&evt_cfg);

    if (BK_OK != audio_pipeline_register(speaker.pipeline, speaker.raw, "raw_write"))
    {
        LOGE("register element fail, %d \n", __LINE__);
        return -1;
    }
    if (BK_OK != audio_pipeline_register(speaker.pipeline, speaker.device, "onboard_speaker"))
    {
        LOGE("register element fail, %d \n", __LINE__);
        return -1;
    }

    if (BK_OK != audio_pipeline_link(speaker.pipeline,
                                     (const char *[])
{"raw_write", "onboard_speaker"
},
2))
    {
        LOGE("pipeline link fail, %d \n", __LINE__);
        return -1;
    }

    if (BK_OK != audio_pipeline_set_listener(speaker.pipeline, speaker.play_evt))
    {
        LOGE("set listener fail, %d \n", __LINE__);
        return -1;
    }

    speaker.evt = audio_event_iface_init(&evt_cfg);
    audio_event_iface_set_listener(speaker.play_evt, speaker.evt);

    return 0;
}

int bta_speaker_deinit(void)
{
    if (BK_OK != audio_pipeline_stop(speaker.pipeline))
    {
        LOGE("play_pipeline stop fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_wait_for_stop(speaker.pipeline))
    {
        LOGE("play_pipeline wait stop fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_terminate(speaker.pipeline))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_unregister(speaker.pipeline, speaker.device))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_unregister(speaker.pipeline, speaker.raw))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_remove_listener(speaker.pipeline))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_event_iface_destroy(speaker.play_evt))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }
    if (BK_OK != audio_event_iface_destroy(speaker.evt))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_pipeline_deinit(speaker.pipeline))
    {
        LOGE("pipeline terminate fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_element_deinit(speaker.device))
    {
        LOGE("element deinit fail, %d \n", __LINE__);
    }

    if (BK_OK != audio_element_deinit(speaker.raw))
    {
        LOGE("element deinit fail, %d \n", __LINE__);
    }

    return 0;
}

static bk_err_t bta_audio_sbc_decoder(uint8_t *data, uint32_t length)
{
    bk_err_t ret;

    ret = bk_sbc_decoder_frame_decode(&bta_audio_info.dec_context.sbc, data, length);

    if (ret < 0)
    {
        LOGE("sbc_decoder_decode error <%d>\n", ret);
        return BK_OK;
    }

    int16_t *dst = (int16_t *)bta_audio_info.dec_context.sbc.pcm_sample;
    int16_t w_len = bta_audio_info.dec_context.sbc.pcm_length * 4;

    if (CONFIG_BOARD_AUDIO_CHANNLE_NUM == 1)
    {
        for (int i = 0; i < bta_audio_info.dec_context.sbc.pcm_length * 2; i++)
        {
            dst[i] = dst[i * 2];
        }
        w_len = bta_audio_info.dec_context.sbc.pcm_length * 2;
    }

    int size = raw_stream_write(speaker.raw, (char *)dst, w_len);

    if (AURACAST_STATE_TURN_ON == bta_auracast_get_state()
        && AURACAST_ROLE_SOURCE == bta_auracast_get_role())
    {
        //if (bta_audio_is_resample())
        {
            bta_resample_write((uint8_t *)dst, w_len);
        }
        //else
        {
            //bta_audio_pcm_ring_buffer_write((uint8_t *)dst, w_len);
        }
    }

    if (size <= 0)
    {
        LOGE("raw_stream_write size fail: %d \n", size);
        return BK_FAIL;
    }
    else
    {
        //LOGI("raw_stream_write size: %d \n", size);
    }

    return BK_OK;
}

static bk_err_t bta_audio_aac_decoder(uint8_t *data, uint32_t length)
{
    bk_err_t ret;
    uint8_t *out_buf = 0;
    uint32_t out_len = 0;

    ret = bk_aac_decoder_decode(&bta_audio_info.dec_context.aac, data, length, &out_buf, &out_len);

    if (ret == 0)
    {
        int16_t *dst = (int16_t *)out_buf;
        int16_t w_len = out_len;
        if (CONFIG_BOARD_AUDIO_CHANNLE_NUM == 1)
        {
            for (uint16_t i = 0; i < out_len / 2; i++)
            {
                dst[i] = dst[i * 2];
            }
            w_len = out_len / 2;
        }
        int size = raw_stream_write(speaker.raw, (char *)dst, w_len);
        if (size <= 0)
        {
            LOGE("raw_stream_write size fail: %d \n", size);
            return BK_FAIL;
        }
        else
        {
            // LOGI("raw_stream_write size: %d \n", size);
        }
    }
    else
    {
        LOGE("aac_decoder_decode error <%d>\n", ret);
    }

    return BK_OK;
}

static bk_err_t bta_audio_lc3_decoder(uint8_t *data, uint32_t length)
{
    bk_err_t ret;
    uint32_t decoder_len = bta_audio_config.dec_info.frame_samples * 2;

    os_memset(bta_audio_info.lc3_dec_buffer, 0x00, length);

    if (length)
    {
        lc3_decoder_proc(&bta_audio_config.dec_info, data, bta_audio_info.lc3_dec_buffer);
    }
    else
    {
        //LOGE("error length\n");
        //lc3_decoder_proc(&bta_audio_config.dec_info, NULL, bta_audio_info.lc3_dec_buffer);
    }

    ret = raw_stream_write(speaker.raw, (char *)bta_audio_info.lc3_dec_buffer, decoder_len);

    if (ret <= 0)
    {
        LOGE("raw_stream_write size fail: %d \n", ret);
    }
    else
    {
        //LOGI("raw_stream_write size: %d \n", size);
    }

    return ret;
}


void bta_speaker_decoded_data_handler(uint8_t format, uint8_t *data, uint32_t length)
{
    uint8 *fb = data;

    if (speaker.running == false)
    {
        LOGE("%s speaker not running\n", __func__);
        return;
    }

    if (CODEC_AUDIO_SBC == format)
    {
        uint8_t payload_header = *fb++;
        uint8_t frame_num = payload_header & 0xF;
        if (length - 1 != bta_audio_info.frame_length * frame_num)
        {
            LOGI("recv undef sbc, payload_header %d, payload_len: %d, frame_num:%d \r\n", payload_header, length - 1, frame_num);
        }
        for (uint8_t i = 0; i < frame_num; i++)
        {
            bta_audio_sbc_decoder(fb, bta_audio_info.frame_length);
            fb += bta_audio_info.frame_length;
        }
    }
    else if (CODEC_AUDIO_AAC == format)
    {
        // LOGI("-> %d \n", msg.len);
        uint8_t *inbuf = &fb[9];
        uint32_t inlen = 0;
        uint8_t  len   = 255;
        do
        {
            inlen += len = *inbuf++;
        }
        while (len == 255);

        bta_audio_aac_decoder(inbuf, inlen);
    }
    else if (CODEC_AUDIO_LC3 == format)
    {
        bta_audio_lc3_decoder(data, length);
    }
    else
    {
        LOGE("%s, Unsupported a2dp codec %d \r\n", __func__, format);
    }
}

static void bta_speaker_encoded_list_clear(void)
{
    bta_encoded_data_t *tmp = NULL;

    do
    {
        tmp = list_pop_edge(&speaker.encoded_list, bta_encoded_data_t, list);

        if (tmp)
        {
            os_free(tmp);
        }
    }
    while (tmp);

    INIT_LIST_HEAD(&speaker.encoded_list);
}

static void bta_speaker_task(void *arg)
{
    xEventGroupClearBits(speaker.event, EVT_EXIT_IND);

    if (BK_OK != audio_pipeline_run(speaker.pipeline))
    {
        LOGE("play_pipeline run fail, %d \n", __LINE__);
        return;
    }

    LOGI("%s init success!! \r\n", __func__);

    while (speaker.running)
    {

        EventBits_t bits = xEventGroupWaitBits(speaker.event, WAITTING_EVENTS, true, true, 300 / bk_get_ms_per_tick());

        if (false == bta_speaker_state_check())
        {
            break;
        }

        if (bits & SPE_EVT_DECODE_DATA_IND)
        {
            bta_encoded_data_t *encoded_data = NULL;

            do
            {
                rtos_lock_mutex(&speaker.encoded_lock);
                encoded_data = list_pop_edge(&speaker.encoded_list, bta_encoded_data_t, list);
                rtos_unlock_mutex(&speaker.encoded_lock);

                if (encoded_data == NULL)
                {
                    break;
                }

                if (encoded_data->length)
                {
                    bta_speaker_decoded_data_handler(encoded_data->format, encoded_data->payload, encoded_data->length);
                }

                os_free(encoded_data);
            }
            while (speaker.running);
        }
    }
    LOGI("%s exit start!! \r\n", __func__);

    bta_speaker_encoded_list_clear();
    rtos_deinit_mutex(&speaker.encoded_lock);


    LOGI("%s end!!\r\n", __func__);

    speaker.thread = NULL;

    bta_speaker_deinit();

    if (speaker.running)
    {
        speaker.running = 0;
        LOGE("!! speaker tash exit error !!\n");
    }

    xEventGroupSetBits(speaker.event, EVT_EXIT_IND);

    rtos_delete_thread(NULL);

}

void bta_speaker_schedule(uint32_t event)
{
    xEventGroupSetBits(speaker.event, event);
}

int bta_speaker_task_init(void)
{
    bk_err_t ret = BK_OK;
    if (!speaker.thread)
    {
        speaker.event = xEventGroupCreate();

        if (speaker.event == NULL)
        {
            LOGE("speaker.event null!\n");
        }

        rtos_init_mutex(&speaker.encoded_lock);

        INIT_LIST_HEAD(&speaker.encoded_list);

        speaker.running = true;

#if SMP_THREAD_USED
        ret = rtos_core1_create_thread(&speaker.thread,
                                       A2DP_SPEAKER_THREAD_PRI,
                                       "bt_a2dp_speaker",
                                       (beken_thread_function_t)bta_speaker_task,
                                       4096,
                                       (beken_thread_arg_t)0);
#else
        ret = rtos_create_thread(&speaker.thread,
                                 A2DP_SPEAKER_THREAD_PRI,
                                 "bt_a2dp_speaker",
                                 (beken_thread_function_t)bta_speaker_task,
                                 4096,
                                 (beken_thread_arg_t)0);
#endif
        if (ret != kNoErr)
        {
            LOGE("speaker task fail \r\n");
        }

        return kNoErr;
    }
    else
    {
        return kInProgressErr;
    }
}

int bta_speaker_task_deinit(void)
{
    if(!speaker.thread)
    {
        LOGE("%s speaker task not runing\n", __func__);
        return 0;
    }

    LOGI("%s +++\n", __func__);

    speaker.running = false;

    xEventGroupWaitBits(speaker.event, EVT_EXIT_IND, true, false, BEKEN_WAIT_FOREVER);
    vEventGroupDelete(speaker.event);

    LOGI("%s ---\n", __func__);

    return 0;
}

void bta_speaker_set_gain_value(uint8_t gain)
{
    speaker.gain = gain;
}




bk_err_t bta_speaker_set_gain(uint8_t gain)
{
    if (speaker.running == false)
    {
        LOGI("%s: error speaker not running\n", __func__);
        return BK_FAIL;
    }

    if (gain == 0)
    {
        bk_aud_dac_mute();
    }

    bta_speaker_set_gain_value(gain);
    onboard_speaker_stream_set_gain(speaker.device, gain);

    if (speaker.gain != 0)
    {
        bk_aud_dac_unmute();
    }

    return BK_OK;
}

int bta_speaker_encoded_data_send(uint8_t format, uint8_t *data, uint16_t length, void *context)
{
    if (length > 2048)
    {
        LOGE("%s error length: %d\n", __func__, length);
        return -1;
    }

    if (speaker.running == false)
    {
        LOGE("speaker task stop, dorp data\n");
        return -1;
    }


    bta_encoded_data_t *encoded_data = (bta_encoded_data_t *)os_malloc(sizeof(bta_encoded_data_t) + length);

    if (encoded_data == NULL)
    {
        LOGE("%s malloc faild: %d\n", __func__, length);
        return -1;
    }

    encoded_data->format = format;
    encoded_data->length = length;
    encoded_data->context = context;

    if (length)
    {
        os_memcpy(encoded_data->payload, data, length);
    }
    else
    {
        LOGD("zero length\n");
    }

    rtos_lock_mutex(&speaker.encoded_lock);
    list_add_tail(&encoded_data->list, &speaker.encoded_list);
    rtos_unlock_mutex(&speaker.encoded_lock);

    xEventGroupSetBits(speaker.event, SPE_EVT_DECODE_DATA_IND);

    return 0;
}

