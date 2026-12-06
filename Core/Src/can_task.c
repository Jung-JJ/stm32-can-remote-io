/*
 * can_task.c
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */


#include "can_task.h"
#include "main.h"

static volatile uint32_t txRequestErrorCount;
static volatile uint32_t controlQueueDropCount;

void CanTask_Run(CAN_HandleTypeDef *can,
        osMessageQueueId_t rxQueue,
        osMessageQueueId_t controlQueue,
        osMessageQueueId_t txQueue,
        osThreadId_t controlTask)
{
	if (CanIo_Start(can, rxQueue, osThreadGetId(), controlTask) != HAL_OK)
	{
		Error_Handler();
	}

    CanTxFrame tx;
    CanRxFrame frame;
    uint8_t txPending = 0U;

    for (;;)
    {
        if (osMessageQueueGetCount(rxQueue) == 0U &&
            osMessageQueueGetCount(txQueue) == 0U && txPending == 0U)
        {
            (void)osThreadFlagsWait(CAN_TASK_FLAG_RX | CAN_TASK_FLAG_TX,
                                    osFlagsWaitAny, 10U);
        }
        else
        {
            (void)osThreadFlagsWait(CAN_TASK_FLAG_RX | CAN_TASK_FLAG_TX,
                                    osFlagsWaitAny, 0U);
        }

    	if (osMessageQueueGet(rxQueue, &frame, NULL, 0U) == osOK)
    	{
    		if(frame.id == 0x201U && frame.length == 3U){
    			IoControlEvent event = {0};
    			uint8_t valid = 0U;

    			event.sequence = frame.data[1];
			event.receivedTick = frame.receivedTick;

    			if(frame.data[0] == 0x01U && (frame.data[2] & 0xFEU) == 0U){
					event.type = IO_EVENT_SET_OUTPUT;
					event.outputBitmap = frame.data[2];
					valid = 1U;
    			}

    			else if(frame.data[0] == 0x03U && frame.data[2] == 0U){
    				event.type = IO_EVENT_RESET;
    				valid = 1U;
    			}

    			if (valid != 0U)
    			{
				if (osMessageQueuePut(controlQueue, &event, 0U, 0U) == osOK)
				{
				    (void)osThreadFlagsSet(controlTask, CONTROL_TASK_FLAG_EVENT);
				}
				else
				{
				    controlQueueDropCount++;
				    (void)osThreadFlagsSet(controlTask, CONTROL_TASK_FLAG_QUEUE_FAULT);
				}
    			}
    		}

            else if (frame.id == 0x700U && frame.length == 1U)
            {
                IoControlEvent event = {0};
                event.type = IO_EVENT_HOST_HEARTBEAT;
                event.outputBitmap = frame.data[0];
                event.receivedTick = frame.receivedTick;
                if (osMessageQueuePut(controlQueue, &event, 0U, 0U) == osOK)
                {
                    (void)osThreadFlagsSet(controlTask, CONTROL_TASK_FLAG_EVENT);
                }
                else
                {
                    controlQueueDropCount++;
                    (void)osThreadFlagsSet(controlTask, CONTROL_TASK_FLAG_QUEUE_FAULT);
                }
            }

    	}

        if (HAL_CAN_GetTxMailboxesFreeLevel(can) != 0U)
        {
            if (txPending == 0U &&
                osMessageQueueGet(txQueue, &tx, NULL, 0U) == osOK)
            {
                txPending = 1U;
            }

            if (txPending != 0U)
            {
                if (CanIo_SendFrame(can, &tx) == HAL_OK)
                {
                    txPending = 0U;
                }
                else
                {
                    txRequestErrorCount++;
                    (void)osThreadFlagsSet(controlTask, CONTROL_TASK_FLAG_INTERNAL);
                }
            }
        }

        osDelay(1U);
    }
}
