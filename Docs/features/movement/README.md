# 이동 (Movement)

기준일 2026-12-09. 이 문서는 지금 코드가 하는 일을 적는다. 왜 이렇게 만들었는지는 [decisions.md](decisions.md)에 결정마다 적었다.
옛 설계 문서(`Docs/plans/sprint-design.md`, `s3-crouch-stealth-design.md`, `stealth-anim-polish-design.md`)는 당시 기록으로 남기고, 지금과 다르면 이 문서를 따른다.

파쿠르는 [../parkour/](../parkour/README.md), 적이 소리와 모습을 알아채는 쪽은 [../stealth/](../stealth/README.md)에 있다.

## 하는 일

- 땅 위 이동 속도가 네 단계다: 웅크려 걷기, 걷기, 조깅(기본), 스프린트.
- 웅크리면 발소리가 나지 않고, 캡슐이 낮아져 낮은 엄폐물 뒤에 숨는다.
- 웅크린 채 점프 키를 누르면 일어서면서 앞의 장애물로 바로 파쿠르를 한다. 몸은 웅크린 자세에서 일어서며 클립으로 섞인다.
- 200 cm 넘게 떨어지면 큰 착지 동작을 재생하고, 그동안 이동 입력을 받지 않는다.
- 이동 속도에 따라 발소리 소음 반경이 정해지고, 떨어진 높이에 따라 착지 소음이 난다.

## 속도 규칙 (`Core/ARMovement.h`, `AARPlayerCharacter`)

| 단계 | 속도 (cm/s) | 입력 | 발소리 반경 (cm) |
|---|---|---|---|
| 웅크려 걷기 | 150 | 웅크리기 키(C) 토글 | 0 |
| 걷기 | 300 | 걷기 키(`WalkAction`)를 누르는 동안 | 400 |
| 조깅 (기본) | 450 | 그냥 이동 | 1200 |
| 스프린트 | 650 | 스프린트 키(`SprintAction`)를 누르는 동안 | 1800 |

- 속도는 `ARMovement::GroundSpeed` 한 곳에서 고른다: 스프린트를 누르고 있고 허용되면 스프린트, 아니면 걷기를 누르고 있으면 걷기, 그 밖은 조깅이다. 둘 다 누르면 스프린트가 이긴다.
- 스프린트가 허용되지 않는 때: 웅크림, 락온 중(옆걸음 이동), 공격 중, 투척 조준 중. 이때는 조깅(또는 걷기) 속도다.
- 락온, 공격, 조준은 자기 입력 없이 시작하고 끝나므로, 이동 입력이 들어올 때마다 속도를 다시 고른다.
- 조깅 450은 적의 추격 속도와 같다. 들킨 뒤에는 시끄러운 스프린트로만 따돌린다.
- 발소리 반경은 걷기와 조깅 사이, 조깅과 스프린트 사이를 속도로 보간한다(`ARNoise::FootstepRadius`). 0.35초마다 한 번 보낸다. 파쿠르 중에는 파쿠르가 끝날 때 자기 소음을 따로 낸다.
- 착지 소음: 150 cm 미만은 소리 없음, 150~600 cm에서 반경 600~1500 cm로 커진다(`ARNoise::LandingRadius`).

## 웅크리기

| 항목 | 값 |
|---|---|
| 캡슐 반높이 | 60 cm (서 있을 때 96) |
| 속도 | 150 cm/s |
| 입력 | 웅크리기 키(C) 토글. 낮은 천장 아래서는 일어서지 못한다(엔진이 막는다) |

- 공격·파쿠르 중에는 웅크리지 않는다. 웅크릴 때 미리 눌러 둔 파쿠르 입력을 지운다.
- 웅크린 채 공격하면 일어서며 공격한다. 공격 클립이 서서 휘두르는 동작이기 때문이다.
- 웅크린 채 스프린트를 누르면 일어서서 달린다.
- 웅크린 채 점프를 누르면 그 자리에서 캡슐을 세우고, 앞에 장애물이 있으면 파쿠르를 한다. 없으면 일어서기만 한다.
- 웅크림에서 시작한 파쿠르는 몽타주가 최소 0.3초(`UARGA_Parkour::CrouchBlendInSeconds`)에 걸쳐 섞여 들어온다. 그동안 애님 인스턴스는 웅크린 자세를 몽타주 밑에 유지한다.

## 애니메이션

- `ABP_Unarmed`(이동 애님 블루프린트)의 부모는 C++ `UARPlayerAnimInstance`다. C++가 `bIsCrouching`을 계산하고, 그래프는 이 값으로 서기 이동과 웅크리기 블렌드 스페이스 사이를 0.2초에 걸쳐 고른다.
- `bIsCrouching`은 캐릭터가 웅크린 동안 참이고, 웅크림에서 시작한 몽타주가 완전히 섞여 들어올 때까지 참으로 남는다.
- 서기 이동은 `BS_Idle_Walk_Run`(방향 × 속도). 650 행의 앞, 왼쪽 앞, 오른쪽 앞 샘플은 스프린트 루프 클립(재생 배율 0.94)이고, 나머지 방향은 조깅 클립을 배율로 맞춘다.
- 웅크리기는 `BS_Crouch`(대기와 8방향 루프).
- 큰 착지는 `HardLandingMontage`(0.64초, 발이 닿는 순간부터 일어설 때까지).
- 스프린트·웅크리기·착지 클립은 GASP와 외부 애니메이션 팩을 이 마네킹으로 리타깃한 것이고, 공개 레포에서는 제외했다.

## 구조

| 파일 | 역할 |
|---|---|
| `Core/ARMovement.h` | 엔진 없이 테스트하는 속도 규칙(`GroundSpeed`) |
| `Core/ARNoise.h` | 발소리·착지 소음 반경 규칙(`FootstepRadius`, `LandingRadius`). 듣는 쪽 규칙은 [../stealth/](../stealth/README.md) |
| `Character/ARPlayerCharacter` | 입력 연결, 속도 갱신(`UpdateGroundSpeed`), 웅크리기·스프린트·점프 처리, 소음 보고, 큰 착지 |
| `Animation/ARPlayerAnimInstance` | `ABP_Unarmed`의 C++ 부모. 그래프가 읽을 `bIsCrouching` 계산 |
| `GAS/ARGA_Parkour` | 웅크림에서 시작한 파쿠르의 블렌드 시간(`CrouchBlendInSeconds`) |

에셋: 입력 `IA_Walk`, `IA_Crouch`, `IA_Sprint`와 `IMC_Default`, 블렌드 스페이스 `BS_Idle_Walk_Run`, `BS_Crouch`, 몽타주 `AM_Land_Hard`.
큰 착지 몽타주와 입력 지정은 `BP_PlayerCharacter`에서 하며, 지정이 없으면 큰 착지는 재생하지 않는다.

## 검증

| 방법 | 내용 | 마지막 결과 (2026-12-09) |
|---|---|---|
| 자동 테스트 | `ActionRoguelike.Movement.GroundSpeed`, `Player.Walk`, `Player.Sprint`, `Player.Crouch`, `Player.CrouchJumpAtWallVaults`, `Noise.FootstepRadius`, `Noise.LandingRadius` | 전체 96/96 통과 |
| 모션 회귀 | 파쿠르 회귀(`Tools/MotionRegression`)에 스프린트 속도 650 케이스 2개(넘기 80 cm, 맨틀 115 cm) | 19/19 통과 |
| 눈으로 확인 | 개발자가 PIE에서 확인 | 남은 일 |

## 남은 일

- 개발자의 PIE 확인: 스프린트 걸음, 450으로 느려진 조깅 걸음, 웅크림에서 파쿠르로 넘어가는 모습.
- 걷다가 파쿠르가 끝난 뒤 제자리걸음처럼 보이는 문제는 [../parkour/](../parkour/README.md#남은-일)에 있다.
- 다음 작업: 슬라이딩(스프린트 중 웅크리기).
- 알려진 한계:
  - 점프 뒤의 착지 소음은 꼭대기가 아니라 뛰어오른 높이부터 잰다.
  - 웅크린 채 공격하면 캡슐이 커지는 동안 휘두르기가 시작된다.
  - 스프린트 행의 옆과 뒤 방향은 조깅 클립을 빠르게 재생한 것이다.
