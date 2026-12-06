# CAN Remote I/O 명령 및 상태 표

이 문서는 현재 STM32 코드와 프로젝트 설계를 구분해 정리한다. 통신 속도는 **500 kbps**, 프레임은 Classical CAN **표준 11비트 ID의 Data Frame**이다. 다중 바이트 수치는 Big Endian으로 전송한다. 아직 전체 빌드와 보드 통신 시험은 하지 않았다.

## CAN ID 요약

| ID | 메시지 | 방향 | DLC | 현재 상태 |
| --- | --- | --- | ---: | --- |
| `0x081` | Urgent Output Disable | Host → STM32 | 1 | RX 인터럽트에서 플래그 전달·출력 차단·Fault 기록 코드 작성 |
| `0x091` | I/O Fault | STM32 → Host | 2 | Fault 변경 시 송신 코드 작성 |
| `0x181` | I/O Status | STM32 → Host | 6 | 명령·Fault 변경 및 20 tick 주기 송신 코드 작성 |
| `0x182` | Virtual Input Status | 가상 입력 → Host | 2 | 선택 항목, 미구현 |
| `0x201` | I/O Command | Host → STM32 | 3 | 수신·명령 검증·LED 제어 코드 작성 |
| `0x700` | Host Heartbeat | Host → STM32 | 1 | Rolling Counter 검사 및 Timeout 판단 코드 작성 |
| `0x701` | I/O Heartbeat | STM32 → Host | 1 | 100 tick 주기 TX 큐 등록 코드 작성 |
| `0x702` | Input Heartbeat | 가상 입력 → Host | 1 | 선택 항목, 미구현 |

현재 STM32 수신 필터는 Bank 0의 **16비트 List 모드**에 `0x081`, `0x201`, `0x700`을 등록하고, 남는 네 번째 슬롯에는 `0x700`을 중복 등록한다. 세 메시지는 FIFO0로 보낸다. 표준 ID와 Data Frame만 일치한다.

## I/O Command — `0x201`

| 바이트 | 이름 | 의미 |
| ---: | --- | --- |
| `data[0]` | Command | `0x01` SET_OUTPUT, `0x03` RESET |
| `data[1]` | Sequence | Host가 새 명령마다 갱신하는 0~255 순번 |
| `data[2]` | Output Bitmap | bit 0: 내장 LED, bit 1~7: 현재 사용 금지 |

| Command | 허용 조건 | 현재 STM32 동작 |
| --- | --- | --- |
| `0x01` SET_OUTPUT | Bitmap이 `0x00` 또는 `0x01` | `0x00`이면 LED OFF, `0x01`이면 LED ON. Heartbeat가 유효하고 FAULT가 없을 때 수락 |
| `0x03` RESET | Bitmap이 반드시 `0x00` | Heartbeat가 유효하고 Sequence가 새 값일 때 FAULT를 해제하고 LED OFF |

SET_OUTPUT은 토글이 아니라 **지정한 출력 상태로 설정**하는 명령이다. 같은 Sequence와 같은 출력값을 다시 받으면 상태 응답을 보낼 수 있지만 명령 Timeout 시각은 갱신하지 않는다. 같은 Sequence로 다른 출력값을 보내면 수락하지 않는다. 새 Sequence는 이전 수락 값과의 8비트 차이가 1~127일 때 수락하며 255에서 0으로 돌아가는 경우도 포함한다.

```bash
cansend can0 201#010101  # Sequence 1, LED ON
cansend can0 201#010200  # Sequence 2, LED OFF
cansend can0 201#030300  # Sequence 3, FAULT RESET 요청
```

위 명령이 수락되려면 Host Heartbeat가 계속 들어와야 한다. LED ON 유지 중에는 **새 Sequence의 유효한 출력 명령**도 계속 보내야 한다.
출력 명령의 설계 갱신 주기는 **50 ms**이며, Host 프로그램은 아직 작성되지 않았다.

## Host Heartbeat — `0x700`

| 바이트 | 의미 |
| ---: | --- |
| `data[0]` | Host의 0~255 rolling counter |

설계 주기는 **100 ms**, STM32의 수신 Timeout은 **300 ms**다. 첫 카운터는 어떤 값이든 허용하고, 이후에는 1씩 증가해야 마지막 수신 시각을 갱신한다. Timeout 후에는 다시 첫 카운터로 받아들이되 Fault는 RESET 전까지 유지한다. 첫 Heartbeat 전에는 LED ON 명령을 수락하지 않는다.

```bash
cansend can0 700#01
```

## 우선 출력 차단 — `0x081`

설계상 DLC는 1, `data[0]`은 `0x01`이다. RX 인터럽트에서 내용 확인 후 Control Task에 긴급 플래그를 직접 설정하므로 RX Queue와 Control Queue가 가득 차도 이 요청은 소프트웨어 큐 삽입에 의존하지 않는다. 단, CAN 하드웨어 수신 FIFO 자체의 오버런까지 막지는 못한다. Control Task는 LED를 끄고 Fault `0x0004`를 기록하며 기존 Control Queue 이벤트를 버린다. 긴급 차단 전에 수신된 오래된 RESET·출력 명령은 수신 시각을 비교해 거부한다. 수신부터 출력 차단까지의 실제 지연 시간은 아직 측정하지 않았다.

```bash
cansend can0 081#01
```

## I/O Status — `0x181`

| 바이트 | 의미 |
| ---: | --- |
| `data[0]` | 장치 상태: `0` INIT, `1` READY, `2` ACTIVE, `3` FAULT |
| `data[1]` | 마지막으로 수락한 명령의 Sequence |
| `data[2]` | 적용한 출력 Bitmap: 현재 `0x00` 또는 `0x01` |
| `data[3]` | 상태 플래그. 아래 표 참조 |
| `data[4]` | Fault Code 상위 바이트 |
| `data[5]` | Fault Code 하위 바이트 |

| `data[3]` 비트 | 값 | 의미 |
| ---: | ---: | --- |
| 0 | `0x01` | `data[1]`의 수락 Sequence가 유효함 |
| 1 | `0x02` | Host Heartbeat가 현재 유효함 |
| 2 | `0x04` | 출력 명령 Timeout FAULT 발생 |
| 3 | `0x08` | FAULT 활성 |
| 4~7 | — | 예약 |

예: Heartbeat가 정상이고 Sequence 1의 LED ON 명령을 수락했다면 상태 데이터는 `02 01 01 03 00 00`이다. `data[0]=2`는 ACTIVE, `data[3]=0x03`은 Sequence 유효와 Heartbeat 유효를 뜻한다. 이것은 **논리적 GPIO 출력 상태의 보고**이며, 외부 부하가 실제로 동작했는지 확인하는 신호는 아니다.

상태 프레임은 변경 시와 **20 tick마다** TX Queue에 등록한다. `0x091` Fault 프레임은 Fault 비트 마스크가 변경될 때 전송하며 `data[0]`이 상위 바이트, `data[1]`이 하위 바이트다. `0x701` Heartbeat는 **100 tick마다** rolling counter 1바이트로 전송한다. 각 주기는 CAN 버스의 실제 송신 완료 시각이 아닌 TX Queue 등록 기준이다.

## Fault Code와 Timeout

Fault Code는 16비트 비트 마스크이며 `data[4]`, `data[5]`에 **상위 바이트부터** 담는다.

| Fault 비트 | 값 | 현재 상태 |
| --- | ---: | --- |
| Host Heartbeat Timeout | `0x0001` | 코드 작성 |
| Output Command Timeout | `0x0002` | 코드 작성 |
| Urgent Output Disable | `0x0004` | 코드 작성 |
| CAN Bus-Off | `0x0008` | 인터럽트 Fault 연결 및 하드웨어 자동 복구 설정 코드 작성 |
| Queue Overflow | `0x0010` | RX·Control·TX Queue 누락 시 출력 차단 및 Fault 연결 코드 작성 |
| Internal Error | `0x0020` | CAN RX/TX 오류 또는 Control Queue 비우기 실패 연결 코드 작성 |

| 조건 | 현재 동작 |
| --- | --- |
| Heartbeat를 한 번 받은 뒤 300 ms 동안 갱신 없음 | LED OFF, Heartbeat FAULT 유지 |
| LED가 ON인 동안 새 Sequence의 유효한 출력 명령이 200 ms 동안 없음 | LED OFF, Command Timeout FAULT 유지 |
| 통신 복구 | FAULT는 자동 해제하지 않음 |
| Heartbeat가 정상이고 CAN Bus-Off 상태가 해제된 뒤 새 Sequence의 RESET 수락 | FAULT 해제, LED OFF. 다시 켜려면 새 SET_OUTPUT 필요 |

이 시간은 현재 RTOS 설정의 **1 tick = 1 ms**를 기준으로 한 코드 설정값이며 실측 응답 시간이 아니다. 일반 CAN 메시지 기반 출력 차단은 안전 인증을 받은 비상정지 기능이 아니다.
