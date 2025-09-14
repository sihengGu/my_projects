/**
 * @file dwin_bll.h
 * @brief 迪文屏串口工具业务逻辑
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
#ifndef __DWIN_BLL_H__
#define __DWIN_BLL_H__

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
void init_dwin_bll(void);
/*============================ INCLUDES ======================================*/

#ifdef __cplusplus
}
#endif

#endif /* __DWIN_BLL_H__ */
