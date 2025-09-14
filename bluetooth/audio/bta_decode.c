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
#include "bta_decode.h"

#include "avdk_list.h"

#include <driver/audio_ring_buff.h>

#include <driver/aud_dac.h>
#include <driver/aud_dac_types.h>
#include <driver/dma.h>
#include "aud_hal.h"
#include "sys_driver.h"
#include <driver/uart.h>


#define TAG "bta_decode"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

#define DAC_RING_BUFFER_SIZE            (1024 * 20)

#define LE_AUDIO_DECODER_BUFFER_SIZE            (9064)

typedef struct
{
    EventGroupHandle_t event;
    beken_thread_t thread;
    uint8_t running;
    beken_mutex_t encoded_lock;
    LIST_HEADER_T encoded_list;

    bta_decode_config_t cfg;
    uint16_t output_length;
    uint8_t *output_buffer;
    uint8_t *work_buffer;

    union
    {
        sbcdecodercontext_t sbc;
        aacdecodercontext_t aac;
        lc3_dec_info_t lc3;
    };


} bta_decode_t;

static bta_decode_t bta_decode = {0};

#define REA_EVT_EXIT_IND                            (1 << 0)
#define REA_EVT_DECODE_DATA_IND                     (1 << 8)

#define REA_WAITTING_EVENTS  (      \
                                    REA_EVT_EXIT_IND                \
                                    | REA_EVT_DECODE_DATA_IND     \
                             )

static bk_err_t bta_decode_sbc_decoder(uint8_t *data, uint32_t length, sbcdecodercontext_t *sbc, bta_decode_config_t *cfg)
{
    bk_err_t ret;

    ret = bk_sbc_decoder_frame_decode(sbc, data, length);

    if (ret < 0)
    {
        LOGE("sbc_decoder_decode error <%d>\n", ret);
        return BK_OK;
    }

    int16_t *dst = (int16_t *)sbc->pcm_sample;
    int16_t w_len = sbc->pcm_length * 4;

    if (CONFIG_BOARD_AUDIO_CHANNLE_NUM == 1)
    {
        for (int i = 0; i < sbc->pcm_length * 2; i++)
        {
            dst[i] = dst[i * 2];
        }
        w_len = sbc->pcm_length * 2;
    }

    if (bta_decode.cfg.cb)
    {
        bta_decode.cfg.cb((uint8_t *)dst, w_len);
    }

    return BK_OK;
}

static bk_err_t bta_decode_aac_decoder(uint8_t *data, uint32_t length, aacdecodercontext_t *aac, bta_decode_config_t *cfg)
{
    bk_err_t ret;
    uint8_t *out_buf = 0;
    uint32_t out_len = 0;

    ret = bk_aac_decoder_decode(aac, data, length, &out_buf, &out_len);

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

        if (bta_decode.cfg.cb)
        {
            bta_decode.cfg.cb((uint8_t *)dst, w_len);
        }
    }
    else
    {
        LOGE("aac_decoder_decode error <%d>\n", ret);
    }

    return BK_OK;
}

static bk_err_t bta_decode_lc3_decoder(uint8_t *data, uint32_t length, lc3_dec_info_t *lc3, bta_decode_config_t *cfg)
{
    uint32_t decoder_len = lc3->frame_samples * lc3->pcm_sbytes * lc3->channel;

    os_memset(bta_decode.output_buffer, 0x00, length);

    if (length)
    {
        lc3_decoder_proc(lc3, data, bta_decode.output_buffer);
    }
    else
    {

    }

    if (bta_decode.cfg.cb)
    {
        bta_decode.cfg.cb(bta_decode.output_buffer, decoder_len);
    }

    return BK_OK;
}

void bta_decode_decoded_data_handler(uint8_t *data, uint32_t length, bta_decode_config_t *cfg)
{
    uint8 *fb = data;

    if (CODEC_AUDIO_SBC == cfg->format)
    {
        uint8_t payload_header = *fb++;
        uint8_t frame_num = payload_header & 0xF;
        if (length - 1 != cfg->frame_length * frame_num)
        {
            LOGI("recv undef sbc, payload_header %d, payload_len: %d, frame_num:%d \r\n", payload_header, length - 1, frame_num);
        }
        for (uint8_t i = 0; i < frame_num; i++)
        {
            bta_decode_sbc_decoder(fb, cfg->frame_length, &bta_decode.sbc, cfg);
            fb += cfg->frame_length;
        }
    }
    else if (CODEC_AUDIO_AAC == cfg->format)
    {
        uint8_t *inbuf = &fb[9];
        uint32_t inlen = 0;
        uint8_t  len   = 255;
        do
        {
            inlen += len = *inbuf++;
        }
        while (len == 255);

        bta_decode_aac_decoder(inbuf, inlen, &bta_decode.aac, cfg);
    }
    else if (CODEC_AUDIO_LC3 == cfg->format)
    {
        bta_decode_lc3_decoder(data, length, &bta_decode.lc3, cfg);
    }
    else
    {
        LOGE("%s, Unsupported a2dp codec %d \r\n", __func__, cfg->format);
    }
}

static void bta_decode_encoded_list_clear(void)
{
    bta_encoded_data_t *tmp = NULL;

    do
    {
        tmp = ilist_get_node(&bta_decode.encoded_list, bta_encoded_data_t, list);

        if (tmp)
        {
            os_free(tmp);
        }
    }
    while (tmp);

    INIT_LIST_HEAD(&bta_decode.encoded_list);
}

static void bta_decode_task(void *arg)
{
    xEventGroupClearBits(bta_decode.event, REA_EVT_EXIT_IND);

    LOGI("%s init success!! \r\n", __func__);

    while (bta_decode.running)
    {

        EventBits_t bits = xEventGroupWaitBits(bta_decode.event, REA_WAITTING_EVENTS, true, false, 300 / bk_get_ms_per_tick());

        if (bits & (REA_EVT_DECODE_DATA_IND))
        {
            bta_encoded_data_t *encoded_data = NULL;

            do
            {
                rtos_lock_mutex(&bta_decode.encoded_lock);
                encoded_data = ilist_get_node(&bta_decode.encoded_list, bta_encoded_data_t, list);
                rtos_unlock_mutex(&bta_decode.encoded_lock);

                if (encoded_data == NULL)
                {
                    break;
                }

                if (encoded_data->length)
                {
                    bta_decode_decoded_data_handler(encoded_data->payload,
                                                    encoded_data->length, &bta_decode.cfg);
                }

                os_free(encoded_data);
            }
            while (bta_decode.running);
        }

    }

    LOGI("%s exit start!! \r\n", __func__);


    bta_decode_encoded_list_clear();
    rtos_deinit_mutex(&bta_decode.encoded_lock);

    if (bta_decode.output_buffer)
    {
        os_free(bta_decode.output_buffer);
        bta_decode.output_buffer = NULL;
    }

    if (bta_decode.work_buffer)
    {
        os_free(bta_decode.work_buffer);
        bta_decode.work_buffer = NULL;
    }

    LOGI("%s end!!\r\n", __func__);

    bta_decode.thread = NULL;

    if (bta_decode.running)
    {
        bta_decode.running = 0;
        LOGE("!! speaker tash exit error !!\n");
    }

    xEventGroupSetBits(bta_decode.event, REA_EVT_EXIT_IND);

    rtos_delete_thread(NULL);

}

static void bta_decode_config(bta_decode_config_t *cfg)
{
    os_memcpy(&bta_decode.cfg, cfg, sizeof(bta_decode_config_t));

    switch (bta_decode.cfg.format)
    {
        case CODEC_AUDIO_SBC:
        {
            bk_sbc_decoder_init(&bta_decode.sbc);
        }
        break;

        case CODEC_AUDIO_AAC:
        {
            int ret = bk_aac_decoder_init(&bta_decode.aac, bta_decode.cfg.sample_rate, bta_decode.cfg.channels);

            if (ret < 0)
            {
                LOGE("aac deocder init fail \n");
            }
        }
        break;

        case CODEC_AUDIO_LC3:
        {
            bta_decode.lc3.channel = cfg->channels;
            bta_decode.lc3.frame_us = cfg->duration;
            bta_decode.lc3.frame_bytes = cfg->frame_length;
            bta_decode.lc3.dec_srate_hz = cfg->sample_rate;
            bta_decode.lc3.pcm_sbytes = 2;
            bta_decode.lc3.frame_cnt = 1;

            bta_decode.lc3.frame_samples = cfg->sample_rate
                                           * cfg->channels / (1000) * (cfg->duration / 1000);
            bta_decode.lc3.bitrate = (cfg->frame_length /* frame bytes */ * 8 * 1000000UL) / 10000;

            bta_decode.work_buffer = os_malloc(LE_AUDIO_DECODER_BUFFER_SIZE);

            if (bta_decode.work_buffer == NULL)
            {
                LOGE("malloc work_buffer fail \n");
                return;
            }

            lc3_decoder_init(&bta_decode.lc3, (uint8_t *)bta_decode.work_buffer);
            bta_decode.output_length = bta_decode.lc3.frame_samples * bta_decode.lc3.pcm_sbytes * bta_decode.lc3.channel;
            bta_decode.output_buffer = os_malloc(bta_decode.output_length);

            if (bta_decode.output_buffer == NULL)
            {
                LOGE("malloc output_buffer fail \n");
                return;
            }
        }
        break;

    }
}

int bta_decode_start(bta_decode_config_t *cfg)
{
    bk_err_t ret = BK_OK;

    if (!bta_decode.thread)
    {
        bta_decode.event = xEventGroupCreate();

        if (bta_decode.event == NULL)
        {
            LOGE("bta_decode.event null!\n");
        }

        rtos_init_mutex(&bta_decode.encoded_lock);

        INIT_LIST_HEAD(&bta_decode.encoded_list);

        bta_decode_config(cfg);

        bta_decode.running = true;

#if SMP_THREAD_USED
        ret = rtos_core1_create_thread(&bta_decode.thread,
                                       BEKEN_DEFAULT_WORKER_PRIORITY - 2,
                                       "bta_decode",
                                       (beken_thread_function_t)bta_decode_task,
                                       4096,
                                       (beken_thread_arg_t)0);
#else
        ret = rtos_create_thread(&bta_decode.thread,
                                 BEKEN_DEFAULT_WORKER_PRIORITY - 2,
                                 "bta_decode",
                                 (beken_thread_function_t)bta_decode_task,
                                 4096,
                                 (beken_thread_arg_t)0);
#endif
        if (ret != BK_OK)
        {
            LOGE("speaker task fail \r\n");
        }

        return BK_OK;
    }
    else
    {
        return BK_FAIL;
    }
}

int bta_decode_stop(void)
{
    LOGI("%s +++\n", __func__);

    bta_decode.running = false;

    if(bta_decode.event)
    {
        xEventGroupWaitBits(bta_decode.event, REA_EVT_EXIT_IND, true, false, BEKEN_WAIT_FOREVER);
        vEventGroupDelete(bta_decode.event);
        bta_decode.event = NULL;
    }

    switch (bta_decode.cfg.format)
    {
        case CODEC_AUDIO_SBC:
        {

        }
        break;

        case CODEC_AUDIO_AAC:
        {
            bk_aac_decoder_deinit(&bta_decode.aac);
        }
        break;

        case CODEC_AUDIO_LC3:
        {

        }
        break;

    }



    LOGI("%s ---\n", __func__);

    return 0;
}

int bta_decode_write(uint8_t *data, uint16_t length)
{
    if (bta_decode.running == false)
    {
        LOGE("%s task not ready\n", __func__);
        return -1;
    }

    if (length > 2048)
    {
        LOGE("%s error length: %d\n", __func__, length);
        return -1;
    }

    bta_encoded_data_t *encoded_data = (bta_encoded_data_t *)os_malloc(sizeof(bta_encoded_data_t) + length);

    encoded_data->length = length;

    if (length)
    {
        os_memcpy(encoded_data->payload, data, length);
    }
    else
    {
        LOGE("zero length\n");
    }

    rtos_lock_mutex(&bta_decode.encoded_lock);
    list_add_tail(&encoded_data->list, &bta_decode.encoded_list);
    rtos_unlock_mutex(&bta_decode.encoded_lock);

    xEventGroupSetBits(bta_decode.event, REA_EVT_DECODE_DATA_IND);

    return 0;
}

uint8_t bta_decode_is_enabled(void)
{
    return bta_decode.running;
}
