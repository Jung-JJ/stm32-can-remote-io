/*
 * can_io.c
 *
 *  Created on: 2026. 12. 2.
 *      Author: jjj
 */

#include "can_io.h"
#include "can_task.h"

static osMessageQueueId_t receiveQueue;
static osThreadId_t receiveTask;
static osThreadId_t controlTaskHandle;
static volatile uint32_t rxQueueDropCount;  // 디버거에서 큐 누락 확인

HAL_StatusTypeDef CanIo_Start(CAN_HandleTypeDef *can,
                              osMessageQueueId_t rxQueue,
                              osThreadId_t canTask,
                              osThreadId_t controlTask)
{
    CAN_FilterTypeDef filter = {0};

    if (can == NULL || rxQueue == NULL || canTask == NULL ||
        controlTask == NULL)
    {
        return HAL_ERROR;
    }

    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDLIST;
    filter.FilterScale = CAN_FILTERSCALE_16BIT;
    /* Four 16-bit list slots; the last slot duplicates an accepted ID. */
    filter.FilterIdHigh = 0x081U << 5;
    filter.FilterIdLow = 0x201U << 5;
    filter.FilterMaskIdHigh = 0x700U << 5;
    filter.FilterMaskIdLow = 0x700U << 5;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = ENABLE;

    receiveQueue = rxQueue;
    receiveTask = canTask;
    controlTaskHandle = controlTask;

    if (HAL_CAN_ConfigFilter(can, &filter) != HAL_OK ||
        HAL_CAN_Start(can) != HAL_OK)
    {
        return HAL_ERROR;
    }

    return HAL_CAN_ActivateNotification(can, CAN_IT_RX_FIFO0_MSG_PENDING |
                                       CAN_IT_RX_FIFO0_OVERRUN |
                                       CAN_IT_BUSOFF |
                                       CAN_IT_ERROR);
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *can)
{
    CAN_RxHeaderTypeDef header;
    CanRxFrame frame = {0};

    if (HAL_CAN_GetRxMessage(can, CAN_RX_FIFO0, &header, frame.data) != HAL_OK)
    {
        (void)osThreadFlagsSet(controlTaskHandle, CONTROL_TASK_FLAG_INTERNAL);
        return;
    }

    if (header.IDE != CAN_ID_STD || header.RTR != CAN_RTR_DATA ||
        header.DLC > 8U)
    {
        return;
    }

    if (header.StdId == 0x081U)
    {
        /* Keep urgent disable independent of both software queues. */
        if (header.DLC == 1U && frame.data[0] == 0x01U)
        {
            (void)osThreadFlagsSet(controlTaskHandle, CONTROL_TASK_FLAG_URGENT);
        }
        return;
    }

    frame.id = header.StdId;
    frame.length = (uint8_t)header.DLC;
    frame.receivedTick = osKernelGetTickCount();

    if (osMessageQueuePut(receiveQueue, &frame, 0U, 0U) == osOK)
    {
        osThreadFlagsSet(receiveTask, CAN_TASK_FLAG_RX);
    }
    else
    {
        rxQueueDropCount++;
        (void)osThreadFlagsSet(controlTaskHandle, CONTROL_TASK_FLAG_QUEUE_FAULT);
    }
}

void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *can)
{
    uint32_t error = HAL_CAN_GetError(can);

    if ((error & HAL_CAN_ERROR_BOF) != 0U)
    {
        (void)osThreadFlagsSet(controlTaskHandle, CONTROL_TASK_FLAG_BUS_OFF);
    }
    if ((error & HAL_CAN_ERROR_RX_FOV0) != 0U)
    {
        (void)osThreadFlagsSet(controlTaskHandle, CONTROL_TASK_FLAG_QUEUE_FAULT);
    }

    (void)HAL_CAN_ResetError(can);
}

HAL_StatusTypeDef CanIo_SendFrame(CAN_HandleTypeDef *can,
                                  CanTxFrame *frame)
{
    CAN_TxHeaderTypeDef header = {0};
    uint32_t mailbox;

    if (can == NULL || frame == NULL ||
        frame->id > 0x7FFU || frame->length > 8U)
    {
        return HAL_ERROR;
    }

    header.StdId = frame->id;
    header.IDE = CAN_ID_STD;
    header.RTR = CAN_RTR_DATA;
    header.DLC = frame->length;

    return HAL_CAN_AddTxMessage(can, &header, frame->data, &mailbox);
}
