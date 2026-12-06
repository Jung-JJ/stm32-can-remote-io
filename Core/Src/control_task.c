/*
 * control_task.c
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */

#include "control_task.h"
#include "can_task.h"
#include "can.h"
#include "main.h"

static volatile uint32_t txQueueDropCount;

#define HOST_HEARTBEAT_TIMEOUT_TICKS 300U
#define OUTPUT_COMMAND_TIMEOUT_TICKS 200U
#define IO_HEARTBEAT_PERIOD_TICKS    100U
#define IO_STATUS_PERIOD_TICKS        20U
#define IO_FAULT_HEARTBEAT          0x0001U
#define IO_FAULT_COMMAND_TIMEOUT    0x0002U
#define IO_FAULT_URGENT_DISABLE     0x0004U
#define IO_FAULT_CAN_BUS_OFF        0x0008U
#define IO_FAULT_QUEUE_OVERFLOW     0x0010U
#define IO_FAULT_INTERNAL           0x0020U

static uint8_t ControlTask_QueueTx(osMessageQueueId_t txQueue,
                                   osThreadId_t canTask,
                                   const CanTxFrame *frame)
{
    if (osMessageQueuePut(txQueue, frame, 0U, 0U) != osOK)
    {
        txQueueDropCount++;
        return 0U;
    }

    (void)osThreadFlagsSet(canTask, CAN_TASK_FLAG_TX);
    return 1U;
}

void ControlTask_Run(osMessageQueueId_t controlQueue,
                     osMessageQueueId_t txQueue,
                     osThreadId_t canTask)
{
    IoControlEvent event;
    uint8_t state = 0U;
    uint32_t lastHeartbeatTick = 0U;
    uint32_t lastCommandTick = 0U;
    uint8_t heartbeatSeen = 0U;
    uint8_t lastAcceptedSequence = 0U;
    uint8_t sequenceValid = 0U;
    IoEventType lastAcceptedType = IO_EVENT_RESET;
    uint16_t faultCode = 0U;
    uint32_t lastHeartbeatTxTick = osKernelGetTickCount();
    uint32_t lastStatusTxTick = lastHeartbeatTxTick;
    uint8_t heartbeatCounter = 0U;
    uint8_t lastHostHeartbeatCounter = 0U;
    uint8_t urgentSeen = 0U;
    uint32_t urgentTick = 0U;
    uint16_t lastFaultQueued = 0U;

    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);

    for (;;)
    {
        uint32_t flags;
        const uint32_t wakeFlags = CONTROL_TASK_FLAG_URGENT |
                                   CONTROL_TASK_FLAG_EVENT |
                                   CONTROL_TASK_FLAG_QUEUE_FAULT |
                                   CONTROL_TASK_FLAG_BUS_OFF |
                                   CONTROL_TASK_FLAG_INTERNAL;

        if (osMessageQueueGetCount(controlQueue) == 0U)
        {
            flags = osThreadFlagsWait(wakeFlags, osFlagsWaitAny, 10U);
        }
        else
        {
            flags = osThreadFlagsWait(wakeFlags, osFlagsWaitAny, 0U);
        }

        osStatus_t queueStatus = osMessageQueueGet(controlQueue, &event, NULL, 0U);
        uint32_t now = osKernelGetTickCount();
        uint8_t heartbeatValid = (heartbeatSeen != 0U &&
            (uint32_t)(now - lastHeartbeatTick) < HOST_HEARTBEAT_TIMEOUT_TICKS);
        uint8_t sendStatus = 0U;

        if ((flags & osFlagsError) != 0U)
        {
            flags = 0U;
        }

        if ((flags & CONTROL_TASK_FLAG_URGENT) != 0U)
        {
            faultCode |= IO_FAULT_URGENT_DISABLE;
            state = 0U;
            urgentTick = now;
            urgentSeen = 1U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
            if (osMessageQueueReset(controlQueue) != osOK)
            {
                faultCode |= IO_FAULT_INTERNAL;
            }
            queueStatus = osErrorResource;
        }

        if ((flags & CONTROL_TASK_FLAG_QUEUE_FAULT) != 0U)
        {
            faultCode |= IO_FAULT_QUEUE_OVERFLOW;
            state = 0U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
        }

        if ((flags & CONTROL_TASK_FLAG_BUS_OFF) != 0U)
        {
            faultCode |= IO_FAULT_CAN_BUS_OFF;
            state = 0U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
        }

        if ((flags & CONTROL_TASK_FLAG_INTERNAL) != 0U)
        {
            faultCode |= IO_FAULT_INTERNAL;
            state = 0U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
        }

        if (heartbeatSeen != 0U && heartbeatValid == 0U &&
            (faultCode & IO_FAULT_HEARTBEAT) == 0U)
        {
            faultCode |= IO_FAULT_HEARTBEAT;
            heartbeatSeen = 0U;
            state = 0U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
        }

        if (state != 0U && faultCode == 0U &&
            (uint32_t)(now - lastCommandTick) >= OUTPUT_COMMAND_TIMEOUT_TICKS)
        {
            faultCode |= IO_FAULT_COMMAND_TIMEOUT;
            state = 0U;
            HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            sendStatus = 1U;
        }

        if (queueStatus == osOK)
        {
        	if (event.type == IO_EVENT_HOST_HEARTBEAT)
            {
                if (heartbeatSeen == 0U ||
                    event.outputBitmap == (uint8_t)(lastHostHeartbeatCounter + 1U))
                {
                    lastHostHeartbeatCounter = event.outputBitmap;
                    lastHeartbeatTick = event.receivedTick;
                    heartbeatSeen = 1U;
                }
            }

            else if (event.type == IO_EVENT_SET_OUTPUT &&
                     heartbeatValid != 0U && faultCode == 0U &&
                     /* Ignore commands received before the latest urgent disable. */
                     (urgentSeen == 0U ||
                      (int32_t)(event.receivedTick - urgentTick) > 0))
            {
                if (sequenceValid == 0U ||
                    ((uint8_t)(event.sequence - lastAcceptedSequence) != 0U &&
                     (uint8_t)(event.sequence - lastAcceptedSequence) < 128U))
                {
                    state = event.outputBitmap;
                    lastCommandTick = event.receivedTick;
                    lastAcceptedSequence = event.sequence;
                    lastAcceptedType = IO_EVENT_SET_OUTPUT;
                    sequenceValid = 1U;
                    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin,
                                      state != 0U ? GPIO_PIN_SET : GPIO_PIN_RESET);
                    sendStatus = 1U;
                }

                else if (lastAcceptedType == IO_EVENT_SET_OUTPUT &&
                         event.outputBitmap == state)
                {
                    /* A duplicate may be acknowledged, but does not renew the deadline. */
                    sendStatus = 1U;
                }
            }

            else if (event.type == IO_EVENT_RESET && heartbeatValid != 0U &&
                     (urgentSeen == 0U ||
                      (int32_t)(event.receivedTick - urgentTick) > 0) &&
                     __HAL_CAN_GET_FLAG(&hcan, CAN_FLAG_BOF) == RESET &&
                     (sequenceValid == 0U ||
                      event.sequence != lastAcceptedSequence))
            {
                faultCode = 0U;
                state = 0U;
                lastFaultQueued = 0U;
                lastAcceptedSequence = event.sequence;
                lastAcceptedType = IO_EVENT_RESET;
                sequenceValid = 1U;
                HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
                sendStatus = 1U;
            }
        }

        else if (queueStatus != osErrorResource)
        {
            Error_Handler();
        }

        if (faultCode != 0U && faultCode != lastFaultQueued)
        {
            CanTxFrame tx = {0};
            tx.id = 0x091U;
            tx.length = 2U;
            tx.data[0] = (uint8_t)(faultCode >> 8);
            tx.data[1] = (uint8_t)faultCode;

            if (ControlTask_QueueTx(txQueue, canTask, &tx) != 0U)
            {
                lastFaultQueued = faultCode;
            }
            else
            {
                faultCode |= IO_FAULT_QUEUE_OVERFLOW;
                state = 0U;
                HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
                sendStatus = 1U;
            }
        }

        if (sendStatus != 0U ||
            (uint32_t)(now - lastStatusTxTick) >= IO_STATUS_PERIOD_TICKS)
        {
            CanTxFrame tx = {0};
            heartbeatValid = (heartbeatSeen != 0U &&
                (uint32_t)(osKernelGetTickCount() - lastHeartbeatTick) <
                HOST_HEARTBEAT_TIMEOUT_TICKS);
            tx.id = 0x181U;
            tx.length = 6U;
            tx.data[0] = faultCode != 0U ? 3U :
                         (heartbeatSeen == 0U ? 0U : (state != 0U ? 2U : 1U));
            tx.data[1] = lastAcceptedSequence;
            tx.data[2] = state;
            tx.data[3] = (sequenceValid != 0U ? 0x01U : 0U) |
                         (heartbeatValid != 0U ? 0x02U : 0U) |
                         ((faultCode & IO_FAULT_COMMAND_TIMEOUT) != 0U ? 0x04U : 0U) |
                         (faultCode != 0U ? 0x08U : 0U);
            tx.data[4] = (uint8_t)(faultCode >> 8);
            tx.data[5] = (uint8_t)faultCode;

            if (ControlTask_QueueTx(txQueue, canTask, &tx) != 0U)
            {
                lastStatusTxTick = now;
            }
            else
            {
                faultCode |= IO_FAULT_QUEUE_OVERFLOW;
                state = 0U;
                HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            }
        }

        if ((uint32_t)(now - lastHeartbeatTxTick) >= IO_HEARTBEAT_PERIOD_TICKS)
        {
            CanTxFrame tx = {0};
            tx.id = 0x701U;
            tx.length = 1U;
            tx.data[0] = heartbeatCounter;

            if (ControlTask_QueueTx(txQueue, canTask, &tx) != 0U)
            {
                heartbeatCounter++;
                lastHeartbeatTxTick = now;
            }
            else
            {
                faultCode |= IO_FAULT_QUEUE_OVERFLOW;
                state = 0U;
                HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
            }
        }
    }
}
