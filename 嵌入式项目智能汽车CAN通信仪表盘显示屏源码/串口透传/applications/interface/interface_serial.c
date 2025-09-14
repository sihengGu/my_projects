/**
 * @file interface_serial.c
 * @brief 上位机串口输入输出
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

#include "interface_serial.h"
#include "interface_dwin.h"

/*============================ MACROS ========================================*/
#define INTERFACE_SERIAL_NAME				"uart1"
#define INTERFACE_SERIAL_THREAD_STACK_SIZE	1024
#define INTERFACE_SERIAL_THREAD_PRO			20
#define INTERFACE_SERIAL_THREAD_SEC			20
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ LOCAL VARIABLES ===============================*/
/*
	串口
	完成量
*/
static struct 
{
	rt_device_t device;
	struct rt_completion cpt;
}interface_serial;

/*============================ PROTOTYPES ====================================*/
/*============================ INTERNAL IMPLEMENTATION =======================*/
static void serail_rx_dealer(void *arg)
{
	static rt_uint8_t rx_buffer[BSP_UART1_RX_BUFSIZE + 1];
	rt_uint16_t len;
	
	while (1)
	{
		rt_completion_wait(&interface_serial.cpt, RT_WAITING_FOREVER);
		// 接收串口数据，而实际接收到的数据长度是由下面的函数返回值告知的。
		len = rt_device_read(interface_serial.device, 0, rx_buffer, BSP_UART1_RX_BUFSIZE);
		// 按理说，串口数据下一步应该交由UART3发送给迪文屏。
		// 但是，相关代码尚未实现；同时，为了能保证代码质量，或者说，进行单元测试，可以将数据直接回传上位机。
		//serial_send(rx_buffer, len);
		dwin_serial_send(rx_buffer, len);
	}
}

static rt_err_t serial_rx_callback(rt_device_t deveice, rt_size_t size)
{
	rt_completion_done(&interface_serial.cpt);
	
	return RT_EOK;
}
/*============================ EXTERNAL IMPLEMENTATION =======================*/
void init_serial(void)
{
	struct serial_configure config = RT_SERIAL_CONFIG_DEFAULT;
	rt_err_t result;
	rt_thread_t thread;

	interface_serial.device = rt_device_find(INTERFACE_SERIAL_NAME);
	RT_ASSERT(interface_serial.device != RT_NULL);
	result = rt_device_control(interface_serial.device, RT_DEVICE_CTRL_CONFIG, &config);
	RT_ASSERT(result == RT_EOK);
	result = rt_device_open(interface_serial.device, RT_DEVICE_FLAG_RX_NON_BLOCKING | RT_DEVICE_FLAG_TX_BLOCKING);
	RT_ASSERT(result == RT_EOK);
	
	rt_completion_init(&interface_serial.cpt);
	
	result = rt_device_set_rx_indicate(interface_serial.device, serial_rx_callback);
	RT_ASSERT(result == RT_EOK);
	
	thread = rt_thread_create("SERAIL_RX", serail_rx_dealer, RT_NULL, 
			INTERFACE_SERIAL_THREAD_STACK_SIZE,
			INTERFACE_SERIAL_THREAD_PRO,
			INTERFACE_SERIAL_THREAD_SEC);
	RT_ASSERT(thread != RT_NULL);
	rt_thread_startup(thread);
}

void serial_send(rt_uint8_t *buff, rt_uint32_t size)
{
	rt_device_write(interface_serial.device, 0, buff, size);
}
