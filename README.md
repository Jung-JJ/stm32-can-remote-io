# CAN 기반 Remote I/O 제어 시스템

STM32F103RB와 Linux Host 사이에서 LED를 원격 제어하는 Classical CAN 학습 프로젝트입니다. 현재 저장소에는 **STM32 펌웨어 코드**가 있으며, Linux Host 프로그램은 아직 없습니다.

- 보드: NUCLEO-F103RB
- CAN: 표준 11비트 ID, Data Frame, 500 kbps
- 펌웨어: STM32 HAL, FreeRTOS/CMSIS-RTOS V2
- 프로토콜: 자체 정의. CANopen 구현은 아닙니다.

## 현재 코드

`0x201` 출력 명령, `0x700` Host 하트비트, `0x081` 긴급 출력 차단을 수신합니다. STM32는 `0x181` 상태, `0x091` Fault, `0x701` 하트비트를 송신하도록 작성했습니다. ID별 데이터 형식과 구현 상태는 [프로토콜 문서](docs/protocol.md)에 정리했습니다.

CAN 수신과 송신은 `Core/Src/can_io.c`와 `Core/Src/can_task.c`, LED 제어와 상태 판단은 `Core/Src/control_task.c`에서 담당합니다.

## 현재 확인 상태

코드 작성 후 **전체 빌드, 보드 송수신, 타임아웃·Fault 복구 동작은 아직 검증하지 않았습니다.** `Debug/`의 기존 빌드 산출물은 Git에 포함하지 않습니다. 다음 작업은 STM32CubeIDE에서 빌드한 뒤 USB-CAN 장치로 실제 프레임과 출력 동작을 확인하는 것입니다.
