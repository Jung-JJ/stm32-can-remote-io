/*
 * control_task.h
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */

#ifndef INC_CONTROL_TASK_H_
#define INC_CONTROL_TASK_H_

#include "can_io.h"
#define CONTROL_TASK_FLAG_URGENT  (1UL << 0)
#define CONTROL_TASK_FLAG_EVENT   (1UL << 1)
#define CONTROL_TASK_FLAG_QUEUE_FAULT (1UL << 2)
#define CONTROL_TASK_FLAG_BUS_OFF     (1UL << 3)
#define CONTROL_TASK_FLAG_INTERNAL    (1UL << 4)

typedef enum
{
    IO_EVENT_SET_OUTPUT,
    IO_EVENT_RESET,
    IO_EVENT_HOST_HEARTBEAT
} IoEventType;

typedef struct
{
    IoEventType type;
    uint8_t sequence;
    uint8_t outputBitmap;
    uint32_t receivedTick;
} IoControlEvent;

void ControlTask_Run(osMessageQueueId_t controlQueue,
                     osMessageQueueId_t txQueue,
                     osThreadId_t canTask);


#endif /* INC_CONTROL_TASK_H_ */
