/**
 * @file interface_curve.c
 * @brief 迪文屏曲线功能
 * @author Zhuhong
 * @version 1.0.0
 * @date 2024-01-06
 *
 * @Copyright (c) 2023, PLKJ Development Team, All rights reserved.
 *
 * @par Change Logs:
 * Date			Author		Notes
 * 2024-01-06	Zhuhong		初始版本
 */
/*============================ INCLUDES ======================================*/
#include <board.h>
#include <string.h>

#include "interface_dwin.h"
#include "interface_curve.h"

#define DBG_LEVEL	DBG_LOG
#define DBG_TAG		"interface_curve"
#include <rtdbg.h>

/*============================ MACROS ========================================*/
#define CLEAN_CURVE_CAHNNEL_INDEX	4
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ LOCAL VARIABLES ===============================*/
static struct curve_clean_info
{
	rt_int16_t curve_channel;
	rt_bool_t used;
}curve_clean_list[DWIN_CURVE_CHANNEL_MAX_COUNT] =
{
	{DWIN_CURVE_CHANNEL1, RT_FALSE},
	{DWIN_CURVE_CHANNEL2, RT_FALSE},
	{DWIN_CURVE_CHANNEL3, RT_FALSE},
	{DWIN_CURVE_CHANNEL4, RT_FALSE},
	{DWIN_CURVE_CHANNEL5, RT_FALSE},
	{DWIN_CURVE_CHANNEL6, RT_FALSE},
	{DWIN_CURVE_CHANNEL7, RT_FALSE},
	{DWIN_CURVE_CHANNEL8, RT_FALSE},
};

static rt_uint8_t curve_data_frame[DWIN_DATA_FRAME_MAX_LENGTH] =
{
	0x5A,
	0xA5,
	0x00,		// 后续字节数	DWIN_DATA_BYTE_COUNT_INDEX
	0x82,
	0x03,
	0x10,
	0x5A,
	0xA5,
	0x00,		// 同时写入的曲线通道个数
	0x00,
};
#define CURVE_CHANNEL_COUNT_INDEX	8
#define CURVE_DATA_START_INDEX		10

static rt_uint8_t one_curve_data_buff[DWIN_CURVE_DATA_MAX_COUNT * 2 + 2] =
{
	0x00,		// 曲线通道编号00~07
	0x00,		// 本次写入的数据个数
};
#define CURVE_CHANNEL_ID_INDEX		0
#define CURVE_DATA_COUNT_INDEX		1
#define CURVE_DATA_OFFSET_INDEX		2

static rt_uint8_t clean_curve_command[] = 
{
	0x5A,
	0xA5,
	0x05,
	0x82,
	0x03,		// 曲线通道编号
	0x00,
	0x00,
	0x00
};

static curve_data_t curve_list[DWIN_CURVE_MAX_COUNT];

static struct curve_window
{
	rt_int16_t curve_index_list[DWIN_CURVE_IN_WINDOW_MAX_COUNT];
	rt_int16_t curve_count;
	rt_bool_t first_show;
}curve_window_list[DWIN_CURVE_WINDOW_MAX_COUNT];

static volatile rt_int16_t current_curve_window_index;
static volatile rt_int16_t last_curve_window_index;
/*============================ PROTOTYPES ====================================*/
/*============================ INTERNAL IMPLEMENTATION =======================*/
static rt_uint16_t get_and_adjust_curve_data(rt_uint16_t curve_id, rt_bool_t all)
{
	curve_data_t *curve = &curve_list[curve_id];
	rt_uint16_t curve_data_count = 0;
	rt_uint16_t *curve_data_list;
	rt_uint16_t index;
	
	curve_data_list = (rt_uint16_t *) (one_curve_data_buff + CURVE_DATA_OFFSET_INDEX);
	rt_mutex_take(curve->mutex, RT_WAITING_FOREVER);
	if (all == RT_TRUE)
	{
		curve_data_count = curve_data_queue_get_all_data(&curve->queue, curve_data_list);
	}
	else 
	{
		curve_data_count = curve_data_queue_get_last_data(&curve->queue, curve_data_list);
	}
	rt_mutex_release(curve->mutex);
	
	if (curve_data_count == 0)
	{
		return curve_data_count;
	}
	
	one_curve_data_buff[CURVE_CHANNEL_ID_INDEX] = curve->curve_channel & 0xFF;
	one_curve_data_buff[CURVE_DATA_COUNT_INDEX] = curve_data_count & 0xFF;
	
	for (index = 0; index < curve_data_count; index++)
	{
		curve_data_list[index] = curve->adjust_fun(curve_data_list[index]);
	}
	
	return curve_data_count;
}

/*============================ EXTERNAL IMPLEMENTATION =======================*/
void curve_show(rt_int16_t curve_window_id, rt_bool_t all)
{
	rt_uint16_t show_curve_data_count = 0;
	rt_uint16_t show_curve_count = 0;
	struct curve_window *curve_window;
	rt_uint16_t index;
	rt_uint16_t one_curve_data_count = 0;
	rt_uint16_t curve_data_offset = CURVE_DATA_START_INDEX;
	
	curve_window = &curve_window_list[curve_window_id];
	show_curve_count = curve_window->curve_count;

	curve_data_frame[CURVE_CHANNEL_COUNT_INDEX] = show_curve_count & 0xFF;
	
	for (index = 0; index < show_curve_count; index++)
	{
		one_curve_data_count = get_and_adjust_curve_data(curve_window->curve_index_list[index], all);
		if (one_curve_data_count <= 0)
		{
			continue;
		}
		// 到这里说明已经取出一条曲线的相关数据，且，已经构成这条曲线的数据
		// 且所形成的曲线数据字节数为：one_curve_data_count * 2 + 2
		// 需要将上述字节内容，复制到curve_data_frame的相关位置。
		// curve_data_frame的相关位置（偏移量）初始值为：CURVE_DATA_START_INDEX
		// 以后，每增加一条curve的数据，偏移量需要加one_curve_data_count * 2 + 2
		rt_memcpy(curve_data_frame + curve_data_offset, one_curve_data_buff, one_curve_data_count * 2 + 2);
		curve_data_offset += one_curve_data_count * 2 + 2;
		
		show_curve_data_count += one_curve_data_count;
	}
	
	if (show_curve_data_count <= 0)
	{
		return;
	}
	
	curve_data_frame[DWIN_DATA_BYTE_COUNT_INDEX] = (curve_data_offset - 3) & 0xFF;
	dwin_serial_send(curve_data_frame, curve_data_offset);
	
/*
	要显示的曲线数据个数 = 0;
	要显示的曲线个数 = 窗口中的曲线个数;
	曲线数据缓存;
	
	for (i = 0; i < 曲线个数; i++)
	{
		本曲线数据个数 = 获取并adjust所有/新增曲线数据();
		if (本曲线数据个数 > 0)
		{
			构建、完善并拼凑迪文曲线命令();
			要显示的曲线数据个数 += 本曲线数据个数;
		}
	}
	
	if (要显示的曲线数据个数 > 0)
		发送迪文曲线串口命令();
		
	手工过程
	将“职责单一”的功能，用函数实现
*/
}

rt_bool_t is_curve_window_first_show(rt_int16_t curve_window_id)
{
	return curve_window_list[curve_window_id].first_show;
}

void set_curve_window_not_first_show(rt_int16_t curve_window_id)
{
	curve_window_list[curve_window_id].first_show = RT_FALSE;
}

rt_int16_t get_current_curve_window(void)
{
	return current_curve_window_index;
}

void set_current_curve_window(rt_int16_t curve_window_id)
{
	if (current_curve_window_index == curve_window_id)
	{
		return;
	}

	if (last_curve_window_index != -1)
	{
		curve_window_list[last_curve_window_index].first_show = RT_TRUE;
	}

	if (current_curve_window_index != -1)
	{
		last_curve_window_index = current_curve_window_index;
	}
	current_curve_window_index = curve_window_id;
}

void add_curve_data(rt_uint16_t curve_id, rt_uint16_t data)
{
	if (curve_id >= DWIN_CURVE_MAX_COUNT)
	{
		LOG_W("curve index (%d) too large!", curve_id);
		RT_ASSERT(0);
	}
	
	rt_mutex_take(curve_list[curve_id].mutex, RT_WAITING_FOREVER);
	curve_data_queue_add_data(&curve_list[curve_id].queue, data);
	rt_mutex_release(curve_list[curve_id].mutex);
}

void add_curve_to_window(rt_uint16_t curve_id, rt_uint16_t curve_window_id)
{
	rt_uint16_t curve_count;
	
	if (curve_id >= DWIN_CURVE_MAX_COUNT)
	{
		LOG_W("curve index (%d) too large!", curve_id);
		RT_ASSERT(0);
	}
	
	if (curve_window_id >= DWIN_CURVE_WINDOW_MAX_COUNT)
	{
		LOG_W("curve window index (%d) too large!", curve_window_id);
		RT_ASSERT(0);
	}
	
	curve_count = curve_window_list[curve_window_id].curve_count;
	curve_window_list[curve_window_id].curve_index_list[curve_count] = curve_id;
	++curve_window_list[curve_window_id].curve_count;
}

void clean_curve(void)
{
	int index;
	
	for (index = 0; index < DWIN_CURVE_CHANNEL_MAX_COUNT; index++)
	{
		if (curve_clean_list[index].used == RT_TRUE)
		{
			clean_curve_command[CLEAN_CURVE_CAHNNEL_INDEX] = curve_clean_list[index].curve_channel & 0xFF;
			clean_curve_command[CLEAN_CURVE_CAHNNEL_INDEX + 1] = (curve_clean_list[index].curve_channel >> 8) & 0xFF;
#if 0			
			{
				int i;
				char str[128];
				char tmp[16];
				
				rt_sprintf(str, "clean command :");
				for (i = 0; i < sizeof(clean_curve_command); i++)
				{
					rt_sprintf(tmp, " %02X", clean_curve_command[i]);
					strcat(str, tmp);
				}
				LOG_I(str);
			}
#endif
			dwin_serial_send(clean_curve_command, sizeof(clean_curve_command));
			// 串口数据的发送，实际上是通过rt_thread提供的底层操作完成的。
			// 有可能是通过线程实现的，也有可能是通过中断实现的；
			// 串口数据发送是耗时的，因此，需要适当的延时。
			rt_thread_mdelay(1);
		}
	}
}

void init_curve(rt_uint16_t curve_id, rt_uint16_t curve_channel, curve_data_adjust_t adjust_fun)
{
	rt_uint16_t index;
	
	if (curve_id >= DWIN_CURVE_MAX_COUNT)
	{
		LOG_W("curve index (%d) too large!", curve_id);
		RT_ASSERT(0);
	}
	
	if (!IS_DWIN_CURVE_CHANNEL(curve_channel))
	{
		LOG_W("error curve channel : %0x4X", curve_channel);
		RT_ASSERT(0);
	}
	
	for (index = 0; index < DWIN_CURVE_CHANNEL_MAX_COUNT; index++)
	{
		if (curve_clean_list[index].curve_channel == curve_channel)
		{
			curve_clean_list[index].used = RT_TRUE;
			break;
		}
	}
	
	curve_data_queue_init(&curve_list[curve_id].queue);
	curve_list[curve_id].curve_channel = ((curve_channel & 0x0F) - 1) >> 1;
	curve_list[curve_id].mutex = rt_mutex_create("CURVE", RT_IPC_FLAG_PRIO);
	
	if (adjust_fun == RT_NULL)
	{
		adjust_fun = default_curve_data_adjust;
	}
	curve_list[curve_id].adjust_fun = adjust_fun;
}

rt_uint16_t default_curve_data_adjust(rt_uint16_t data)
{
	return data;
}
