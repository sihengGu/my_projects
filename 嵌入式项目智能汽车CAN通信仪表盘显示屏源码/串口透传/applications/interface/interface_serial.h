/**
 * @file interface_serial.h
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
#ifndef __INTERFACE_SERIAL_H__
#define __INTERFACE_SERIAL_H__

/*============================ INCLUDES ======================================*/
#include <rtthread.h>
#include <rtdevice.h>

#ifdef __cplusplus
extern "C" {
#endif

/*============================ MACROS ========================================*/
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ PROTOTYPES ====================================*/
void init_serial(void);
void serial_send(rt_uint8_t *buff, rt_uint32_t size);
/*============================ INCLUDES ======================================*/

#ifdef __cplusplus
}
#endif

#endif /* __INTERFACE_SERIAL_H__ */
