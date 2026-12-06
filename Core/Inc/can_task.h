/*
 * can_task.h
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */

#ifndef INC_CAN_TASK_H_
#define INC_CAN_TASK_H_

#include "can_io.h"
#include "control_task.h"

#define CAN_TASK_FLAG_RX  (1UL << 0)
#define CAN_TASK_FLAG_TX  (1UL << 1)

void CanTask_Run(CAN_HandleTypeDef *can,
                 osMessageQueueId_t rxQueue,
                 osMessageQueueId_t controlQueue,
                 osMessageQueueId_t txQueue,
                 osThreadId_t controlTask);

#endif /* INC_CAN_TASK_H_ */
