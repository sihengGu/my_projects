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


#include "bluetooth_config.h"
#include "bta_event.h"



#include "bta_dac.h"

#include "avdk_list.h"

#include <driver/audio_ring_buff.h>

#include <driver/aud_dac.h>
#include <driver/aud_dac_types.h>
#include <driver/dma.h>
#include <bk_general_dma.h>
#include "aud_hal.h"
#include "sys_driver.h"
#include <driver/uart.h>


#define TAG "bta_dac"

#define LOGI(...) BK_LOGI(TAG, ##__VA_ARGS__)
#define LOGW(...) BK_LOGW(TAG, ##__VA_ARGS__)
#define LOGE(...) BK_LOGE(TAG, ##__VA_ARGS__)
#define LOGD(...) BK_LOGD(TAG, ##__VA_ARGS__)

#define GPIO_DVP_D0     (32)
#define GPIO_DVP_D1     (33)
#define GPIO_DVP_D2     (34)
#define GPIO_DVP_D3     (35)
#define GPIO_DVP_D4     (36)
#define GPIO_DVP_D5     (37)
#define GPIO_DVP_D6     (38)
#define GPIO_DVP_D7     (39)

//#define RING_BUFFER_PSRAM

#ifdef RING_BUFFER_PSRAM
#define DAC_RING_BUFFER_SIZE            (1024 * 900)
#else
#define DAC_RING_BUFFER_SIZE            (1024 * 40)
#endif

#define DAC_DROP_COUNT      (15)


typedef struct
{
    uint8_t *speaker_ring_buffer;
    RingBufferContext speaker_rb;
    dma_id_t dac_dma_id;
    uint8_t state;
    uint32_t pcm_length;
    uint32_t drop_count;
    uint8_t gain;
    bta_dac_config_t cfg;
    beken_mutex_t lock;
    beken_timer_t mute_timer_t;
} bta_dac_t;

static bta_dac_t bta_dac;


static bk_err_t bta_dac_config(bta_dac_config_t *cfg)
{
    bk_err_t ret = BK_OK;
    aud_dac_config_t dac_config = DEFAULT_AUD_DAC_CONFIG();

    dac_config.dac_chl = AUD_DAC_CHL_L;
    dac_config.samp_rate = cfg->sample_rate;
    dac_config.dac_gain = 18;

    LOGE("%s %d\n", __func__, sizeof(aud_dac_config_t));

    /* init audio dac */
    ret = bk_aud_dac_init(&dac_config);
    if (ret != BK_OK)
    {
        LOGE("init audio dac fail \r\n");
        goto aud_dac_exit;
    }

    return BK_OK;

aud_dac_exit:
    LOGE("audio dac config fail \r\n");
    bk_aud_driver_deinit();
    return BK_FAIL;
}

static void bta_dac_dma_finish_isr(dma_id_t dma_id)
{
#if 0
    if (ring_buffer_get_fill_size(&bta_dac.speaker_rb) < bta_dac.pcm_length)
    {
        LOGE("data miss ?: %d\n", ring_buffer_get_fill_size(&bta_dac.speaker_rb));
        //ring_buffer_write(&bta_dac.speaker_rb, zero_data, bta_dac.pcm_length * 2);
    }
#endif
}

static bk_err_t bta_dac_dac_dma_config(dma_id_t dma_id, uint8_t *ring_buff_addr, uint32_t ring_buff_size, uint32_t transfer_len)
{
    bk_err_t ret = BK_OK;
    dma_config_t dma_config;
    uint32_t dac_port_addr;

    os_memset(&dma_config, 0, sizeof(dma_config_t));

    dma_config.mode = DMA_WORK_MODE_REPEAT;
    dma_config.chan_prio = 1;
    dma_config.src.dev = DMA_DEV_DTCM;
    dma_config.src.width = DMA_DATA_WIDTH_32BITS;
    dma_config.dst.dev = DMA_DEV_AUDIO;
    dma_config.dst.width = DMA_DATA_WIDTH_16BITS;

    /* get dac fifo address */
    if (bk_aud_dac_get_fifo_addr(&dac_port_addr) != BK_OK)
    {
        LOGE("get dac fifo address failed\r\n");
        return BK_FAIL;
    }
    else
    {
        dma_config.dst.addr_inc_en = DMA_ADDR_INC_ENABLE;
        dma_config.dst.addr_loop_en = DMA_ADDR_LOOP_ENABLE;
        dma_config.dst.start_addr = dac_port_addr;
        dma_config.dst.end_addr = dac_port_addr + 4;
    }
    dma_config.src.addr_inc_en = DMA_ADDR_INC_ENABLE;
    dma_config.src.addr_loop_en = DMA_ADDR_LOOP_ENABLE;
    dma_config.src.start_addr = (uint32_t)ring_buff_addr;
    dma_config.src.end_addr = (uint32_t)(ring_buff_addr) + ring_buff_size;

    /* init dma channel */
    ret = bk_dma_init(dma_id, &dma_config);
    if (ret != BK_OK)
    {
        LOGE("audio dac dma channel init fail \r\n");
        return BK_FAIL;
    }

#if (CONFIG_SPE)
    bk_dma_set_dest_sec_attr(dma_id, DMA_ATTR_SEC);
    bk_dma_set_src_sec_attr(dma_id, DMA_ATTR_SEC);
#endif

    /* set dma transfer length */
    bk_dma_set_transfer_len(dma_id, transfer_len);

    //register isr
    bk_dma_register_isr(dma_id, NULL, (void *)bta_dac_dma_finish_isr);
    bk_dma_enable_finish_interrupt(dma_id);

    //bk_dma_start(dma_id);

    return BK_OK;
}

uint32_t bta_dac_get_fill_size(void)
{
    return ring_buffer_get_fill_size(&bta_dac.speaker_rb);
}

uint8_t bta_dac_get_state(void)
{
    return bta_dac.state;
}

int bta_dac_init(bta_dac_config_t *cfg)
{
    bk_err_t ret;

    os_memcpy(&bta_dac.cfg, cfg, sizeof(bta_dac_config_t));

    bta_dac.state = DAC_STATE_INVALID;

    if(bta_dac.lock)
    {
        rtos_deinit_mutex(&bta_dac.lock);
        bta_dac.lock = NULL;
    }

    rtos_init_mutex(&bta_dac.lock);

    bta_dac.pcm_length = (bta_dac.cfg.sample_rate * bta_dac.cfg.duration / (1000 * 1000)) * 2;

#ifdef RING_BUFFER_PSRAM
    bta_dac.speaker_ring_buffer = psram_malloc(DAC_RING_BUFFER_SIZE);
#else
    bta_dac.speaker_ring_buffer = os_malloc(DAC_RING_BUFFER_SIZE);
#endif

    if (bta_dac.speaker_ring_buffer == NULL)
    {
        LOGE("malloc speaker_ring_buffer ring buffer\r\n");
        goto error;
    }

    LOGI("%s pcm length: %d, %d\n", __func__, bta_dac.pcm_length, bta_dac.cfg.sample_rate);

    ret = bta_dac_config(&bta_dac.cfg);

    if (ret != BK_OK)
    {
        LOGE("audio adc init fail\n");
        return BK_FAIL;
    }

    bta_dac.dac_dma_id = bk_dma_alloc(DMA_DEV_AUDIO);

    if ((bta_dac.dac_dma_id < DMA_ID_0) || (bta_dac.dac_dma_id >= DMA_ID_MAX))
    {
        LOGE("malloc dma fail\n");
        return BK_FAIL;
    }

    ret = bta_dac_dac_dma_config(bta_dac.dac_dma_id, bta_dac.speaker_ring_buffer, DAC_RING_BUFFER_SIZE, bta_dac.pcm_length);

    if (ret != BK_OK)
    {
        LOGE("config audio adc dma fail\n");
        goto error;
    }

    ring_buffer_init(&bta_dac.speaker_rb, (uint8_t *)bta_dac.speaker_ring_buffer, DAC_RING_BUFFER_SIZE, bta_dac.dac_dma_id, RB_DMA_TYPE_READ);

    bta_dac.state = DAC_STATE_STOP;
    bta_dac.drop_count = 10;

    return BK_OK;


error:
    LOGE("%s fail\n", __func__);

    return BK_FAIL;
}

int bta_dac_write(uint8_t *data, uint32_t length)
{
    uint32_t free_size = ring_buffer_get_free_size(&bta_dac.speaker_rb);
    if (free_size > length)
    {
        ring_buffer_write(&bta_dac.speaker_rb, data, length);
        return length;
    }

    LOGE("%s fail, %d, %d, %X, %p, %d, %d, %p, %p, %d, %d\n", __func__, free_size, length,
         dma_get_src_read_addr(bta_dac.dac_dma_id), bta_dac.speaker_ring_buffer,
         bta_dac.speaker_rb.rp, bta_dac.speaker_rb.wp,
         bta_dac.speaker_ring_buffer + bta_dac.speaker_rb.rp,
         bta_dac.speaker_ring_buffer + bta_dac.speaker_rb.wp,
         bta_dac.speaker_rb.capacity,
         ring_buffer_get_fill_size(&bta_dac.speaker_rb));
    return -1;
}

static void bta_start_mute_timer_handle(void *arg)
{
    rtos_stop_timer(&bta_dac.mute_timer_t);
    bk_aud_dac_unmute();
}

int bta_dac_start(void)
{
    bk_err_t ret = BK_FAIL;

    LOGE("%s\n", __func__);

    bk_dma_enable_finish_interrupt(bta_dac.dac_dma_id);

    bk_aud_dac_mute();

    if(rtos_is_timer_init(&bta_dac.mute_timer_t))
    {
        if(rtos_is_timer_running(&bta_dac.mute_timer_t))
        {
            rtos_stop_timer(&bta_dac.mute_timer_t);
        }

        rtos_deinit_timer(&bta_dac.mute_timer_t);
    }

    os_memset(&bta_dac.mute_timer_t, 0, sizeof(bta_dac.mute_timer_t));

    rtos_init_timer(&bta_dac.mute_timer_t, 80, bta_start_mute_timer_handle, NULL);

    rtos_start_timer(&bta_dac.mute_timer_t);

    ret = bk_dma_start(bta_dac.dac_dma_id);

    if (ret != BK_OK)
    {
        LOGE("start dma fail \r\n");
    }

    ret = bk_aud_dac_start();

    if (ret != BK_OK)
    {
        LOGE("start dac fail \r\n");
    }

    bta_dac.state = DAC_STATE_START;

    return ret;
}

int bta_dac_stop(void)
{
    LOGE("%s\n", __func__);

    bta_dac.state = DAC_STATE_STOP;

    bk_aud_dac_mute();

    bk_aud_dac_stop();
    bk_dma_stop(bta_dac.dac_dma_id);
    bk_dma_disable_finish_interrupt(bta_dac.dac_dma_id);
    ring_buffer_clear(&bta_dac.speaker_rb);

    if(rtos_is_timer_init(&bta_dac.mute_timer_t))
    {
        if(rtos_is_timer_running(&bta_dac.mute_timer_t))
        {
            rtos_stop_timer(&bta_dac.mute_timer_t);
        }

        rtos_deinit_timer(&bta_dac.mute_timer_t);
    }

    os_memset(&bta_dac.mute_timer_t, 0, sizeof(bta_dac.mute_timer_t));

    return BK_OK;
}

int bta_dac_deinit(void)
{
    LOGE("%s\n", __func__);

    bta_dac.state = DAC_STATE_INVALID;

    bk_aud_dac_mute();

    bk_aud_dac_stop();
    bk_dma_stop(bta_dac.dac_dma_id);
    bk_dma_disable_finish_interrupt(bta_dac.dac_dma_id);
    bk_dma_free(DMA_DEV_AUDIO, bta_dac.dac_dma_id);
    bk_aud_dac_deinit();
    ring_buffer_clear(&bta_dac.speaker_rb);

    if (bta_dac.speaker_ring_buffer)
    {
        os_free(bta_dac.speaker_ring_buffer);
        bta_dac.speaker_ring_buffer = NULL;
    }

    if(bta_dac.lock)
    {
        rtos_deinit_mutex(&bta_dac.lock);
        bta_dac.lock = NULL;
    }

    return BK_OK;
}

uint16_t bta_dac_get_pcm_length(void)
{
    return bta_dac.pcm_length;
}

void bta_dac_set_gain_value(uint8_t gain)
{
    bta_dac.gain = gain;
}

bk_err_t bta_dac_set_gain(uint8_t gain)
{
    bta_dac_set_gain_value(gain);
    bk_aud_dac_set_gain(gain);

    if (gain == 0)
    {
        bk_aud_dac_mute();
    }
    else
    {
        bk_aud_dac_unmute();
    }

    return BK_OK;
}

