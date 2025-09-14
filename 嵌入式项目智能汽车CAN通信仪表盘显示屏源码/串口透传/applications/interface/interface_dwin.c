/**
 * @file interface_dwin.c
 * @brief 迪文屏串口输入输出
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
#include "interface_serial.h"

/*============================ MACROS ========================================*/
#define INTERFACE_DWIN_SERIAL_NAME					"uart3"
#define INTERFACE_DWIN_SERIAL_THREAD_STACK_SIZE		1024
#define INTERFACE_DWIN_SERIAL_THREAD_PRO			20
#define INTERFACE_DWIN_SERIAL_THREAD_SEC			20
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ LOCAL VARIABLES ===============================*/
static struct 
{
	rt_device_t device;
	struct rt_completion cpt;
}interface_dwin_serial;

/*============================ PROTOTYPES ====================================*/
/*============================ INTERNAL IMPLEMENTATION =======================*/
static void dwin_serail_rx_dealer(void *arg)
{
	static rt_uint8_t rx_buffer[BSP_UART3_RX_BUFSIZE + 1];
	rt_uint16_t len;
	
	while (1)
	{
		rt_completion_wait(&interface_dwin_serial.cpt, RT_WAITING_FOREVER);
		len = rt_device_read(interface_dwin_serial.device, 0, rx_buffer, BSP_UART3_RX_BUFSIZE);
		// 接收迪文屏串口数据，应该交由UART1上传到上位机。
		serial_send(rx_buffer, len);
	}
}

static rt_err_t dwin_serial_rx_callback(rt_device_t deveice, rt_size_t size)
{
	rt_completion_done(&interface_dwin_serial.cpt);
	
	return RT_EOK;
}
/*============================ EXTERNAL IMPLEMENTATION =======================*/
void init_dwin_serial(void)
{
	struct serial_configure config = RT_SERIAL_CONFIG_DEFAULT;
	rt_err_t result;
	rt_thread_t thread;

	interface_dwin_serial.device = rt_device_find(INTERFACE_DWIN_SERIAL_NAME);
	RT_ASSERT(interface_dwin_serial.device != RT_NULL);
	result = rt_device_control(interface_dwin_serial.device, RT_DEVICE_CTRL_CONFIG, &config);
	RT_ASSERT(result == RT_EOK);
	result = rt_device_open(interface_dwin_serial.device, RT_DEVICE_FLAG_RX_NON_BLOCKING | RT_DEVICE_FLAG_TX_BLOCKING);
	RT_ASSERT(result == RT_EOK);
	
	rt_completion_init(&interface_dwin_serial.cpt);
	
	result = rt_device_set_rx_indicate(interface_dwin_serial.device, dwin_serial_rx_callback);
	RT_ASSERT(result == RT_EOK);
	
	thread = rt_thread_create("DWIN_RX", dwin_serail_rx_dealer, RT_NULL, 
			INTERFACE_DWIN_SERIAL_THREAD_STACK_SIZE,
			INTERFACE_DWIN_SERIAL_THREAD_PRO,
			INTERFACE_DWIN_SERIAL_THREAD_SEC);
	RT_ASSERT(thread != RT_NULL);
	rt_thread_startup(thread);
}

void dwin_serial_send(rt_uint8_t *buff, rt_uint32_t size)
{
	// UART3发送的串口数据，会被迪文屏所接收！
	rt_device_write(interface_dwin_serial.device, 0, buff, size);
}
