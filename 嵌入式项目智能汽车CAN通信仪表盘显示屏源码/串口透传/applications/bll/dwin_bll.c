/**
 * @file .c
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
/*============================ INCLUDES ======================================*/
#include <board.h>

#include "interface_dwin.h"
#include "interface_serial.h"
#include "dwin_bll.h"

/*============================ MACROS ========================================*/
/*============================ TYPES =========================================*/
/*============================ GLOBAL VARIABLES ==============================*/
/*============================ LOCAL VARIABLES ===============================*/
/*============================ PROTOTYPES ====================================*/
/*============================ INTERNAL IMPLEMENTATION =======================*/
/*============================ EXTERNAL IMPLEMENTATION =======================*/
void init_dwin_bll(void)
{
	init_serial();
	init_dwin_serial();
}
