/*
 * can_io.h
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */

#ifndef INC_CAN_IO_H_
#define INC_CAN_IO_H_

#include <stdint.h>
#include "cmsis_os2.h"
#include "stm32f1xx_hal.h"

typedef struct{
	uint32_t id;
	uint8_t length;
	uint8_t data[8];
	uint32_t receivedTick;
}CanRxFrame;

typedef struct
{
    uint32_t id;
    uint8_t length;
    uint8_t data[8];
} CanTxFrame;

HAL_StatusTypeDef CanIo_Start(CAN_HandleTypeDef *can,
                              osMessageQueueId_t rxQueue,
                              osThreadId_t canTask,
                              osThreadId_t controlTask);

HAL_StatusTypeDef CanIo_SendFrame(CAN_HandleTypeDef *can,
                                  CanTxFrame *frame);

#endif /* INC_CAN_IO_H_ */
