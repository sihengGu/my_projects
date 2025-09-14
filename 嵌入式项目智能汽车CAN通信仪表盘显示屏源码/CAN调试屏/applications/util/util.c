/**
 * @file util.c
 * @brief 伪链表数据队列工具
 * @author Zhuhong
 * @version 1.0.0
 * @date 2023-09-05
 *
 * @Copyright (c) 2023, PLKJ Development Team, All rights reserved.
 *
 * @par Change Logs:
 * Date			Author		Notes
 * 2023-09-05	Zhuhong		初始版本
 */
/*============================ INCLUDES ======================================*/
#include <rtthread.h>
#include <rtdevice.h>

#include "util.h"

#define DBG_LEVEL	DBG_LOG
#define DBG_TAG		"util"
#include <rtdbg.h>

/*============================ MACROS ========================================*/
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ LOCAL VARIABLES ===============================*/
/*============================ PROTOTYPES ====================================*/
/*============================ INTERNAL IMPLEMENTATION =======================*/
/*============================ EXTERNAL IMPLEMENTATION =======================*/
void curve_data_queue_init(curve_data_queue_t *queue)
{
	rt_uint16_t index;
	
	for (index = 0; index < MAX_COUNT; index++)
	{
		queue->queue[index].next = (index + 1) % MAX_COUNT;
	}
	queue->head = queue->tail = queue->read_point = 0;
}

void curve_data_queue_add_data(curve_data_queue_t *queue, rt_uint16_t data)
{
	queue->queue[queue->tail].data = data;
	queue->tail = queue->queue[queue->tail].next;
	if (queue->tail == queue->head)
	{
		queue->head = queue->queue[queue->head].next;
	}
}

rt_uint16_t curve_data_queue_get_all_data(curve_data_queue_t *queue, rt_uint16_t *buff)
{
	rt_uint16_t index = 0;
	rt_uint16_t head;
	
	head = queue->head;
	while (head != queue->tail)
	{
		buff[index++] = queue->queue[head].data;
		head = queue->queue[head].next;
	}
	queue->read_point = queue->tail;
	
	return index;
}

rt_uint16_t curve_data_queue_get_last_data(curve_data_queue_t *queue, rt_uint16_t *buff)
{
	rt_uint16_t index = 0;
	rt_uint16_t head;
	
	head = queue->read_point;
	while (head != queue->tail)
	{
		buff[index++] = queue->queue[head].data;
		head = queue->queue[head].next;
	}
	queue->read_point = queue->tail;
	
	return index;
}
