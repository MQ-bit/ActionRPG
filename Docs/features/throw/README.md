# 끌어와 던지기 (Pull and Launch)

기준일 2026-12-30. 이 문서는 지금 코드가 하는 일을 적는다. 왜 이렇게 만들었는지는 [decisions.md](decisions.md)에 결정마다 적었다.
2026-12-13에 "병을 주워서 던지기"에서 "가까운 물건을 끌어와 던지기"로 바뀌었다(ADR-8). 옛 설계 문서(`Docs/plans/s4-decoy-throw-design.md`)는 당시 기록이다.

## 하는 일

- 조준 키를 누르면 가까이 있는 물건 가운데 화면 중앙에 가까운 하나가 손 옆으로 날아와 뜬다. 주울 필요가 없고, 들고 다니는 개수도 없다.
- 누르는 동안 카메라가 오른쪽 어깨 뒤로 다가오고, 몸이 카메라 방향을 본다(조준 카메라). GASP 회전 모드는 Aim이라, 서서 카메라를 50° 넘게 돌리면 다리가 발을 디디며 따라 돈다(제자리 회전). 상체는 손을 들어 물건을 잡고 있는 자세를 취한다: 드는 동작을 한 번 재생한 뒤 잡고 있는 동작을 키를 뗄 때까지 반복한다(다리는 이동 애니메이션).
- 누르는 동안 카메라 가운데가 가리키는 지점까지의 궤적을 작은 구로 보여 준다. 착지점에는 큰 구를 그린다.
- 키를 떼면 그 지점으로 물건을 날린다. 몸이 던지는 방향으로 돈다. 에너지 25를 쓴다.
- 물건은 처음 닿은 곳에서 부서지며 소음이 난다. 그 소리를 들은 적이 그 자리로 조사하러 간다([../stealth/](../stealth/)).
- 적에게 맞으면 피해를 준다(병 40, 상자 60). 같은 편에게는 피해가 없다.
- 웅크린 채 던질 수 있고, 던져도 일어서지 않는다. 걸으며 던지면 다리는 계속 걷는다(상체에만 재생).
- 서서 던지면 클립 전체(발 디딤, 골반 회전 포함)를 재생한다. 던지는 중에 이동 입력이 들어오면 같은 위치에서 상체 몽타주로 넘기고, 다리만 0.25초에 걸쳐 이동 애니메이션으로 돌아간다.

## 규칙과 수치

| 항목 | 값 | 자리 |
|---|---|---|
| 끌어올 수 있는 거리 | 1200 cm | `UARThrowComponent::PullRange` |
| 끌려오는 시간 | 초속 1000 cm로 계산해 0.65~1초 안으로 맞춘다 | `PullSpeed`, `MinPullSeconds`, `MaxPullSeconds` |
| 든 물건이 뜨는 자리를 따라가는 빠르기 | 보간 속도 12 | `PullInterpSpeed` |
| 에너지 비용 | 25 | `UARGA_Throw`의 `EnergyCost` |
| 던지는 속력 | 6000 cm/s | `ThrowSpeed` |
| 날아가는 동안 중력 | 0 (총알처럼 직선) | `FlightGravityScale` |
| 조준 거리 | 10000 cm (카메라 가운데에서 Visibility 선) | `AimTraceDistance` |
| 조준 중 뜨는 자리 | 밀기 방식: 몸 중심에서 앞 200, 오른쪽 60, 위 75 cm (머리 높이, 뻗은 왼팔 너머. Control의 Launch처럼 멀리서 붙잡는다). 두 손 방식: 앞 78, 오른쪽 1, 위 48 cm (뻗은 두 손 사이) | 방식 에셋의 `HoldOffset` |
| 벽 앞 | 뜨는 자리와 놓는 위치까지 몸에서 물건 크기의 구를 쓸어, 벽이 있으면 그 앞에서 멈춘다(든 물건은 충돌이 꺼져 있어 벽 속에서 발사되지 않게) | `UARThrowComponent::OffsetInReach` |
| 놓는 위치 | 밀기 방식: 조준 중 자리와 같음 (떠 있던 자리에서 그대로 날아간다). 두 손 방식: 조준 중 자리와 같음 | 방식 에셋의 `ReleaseOffset` |
| 놓는 시간 | 밀기 방식: 키를 뗀 뒤 0.2초 (손이 가장 앞으로 나간 순간). 두 손 방식: 0.05초 (발사 반동이 시작되는 순간) | 방식 에셋의 `ReleaseDelaySeconds` |
| 미리보기 | 0.05초 간격, 2.5초 앞까지 | `PreviewStepSeconds`, `PreviewSeconds` |
| 조준 카메라 거리 | 200 cm (평소 400) | `AARPlayerCharacter::AimArmLength` |
| 조준 카메라 치우침 | 오른쪽 90, 위 55 cm | `AimSocketOffset` |
| 카메라 전환 빠르기 | 보간 속도 10 | `AimCameraInterpSpeed` |
| 피해 | 병 40, 상자 60 | `AARThrowable::Damage` (맵의 액터마다 지정) |
| 부서지는 소리 반경 | 1500 cm | `AARThrowable::NoiseRadius` |

- 끌어올 물건: 거리 안에 있고, 플레이어 눈에서 물건까지 가로막는 것이 없는 것 중 점수가 가장 낮은 하나. 점수는 화면 중앙에서 벗어난 각도(도)에 거리 1 m마다 3을 더한 값이다(`GrabDegreesPerMeter`). 벽 뒤의 물건은 끌려오지 않는다.
- 에너지가 25보다 적으면 조준 키를 눌러도 물건이 오지 않는다.
- 에너지는 물건이 손을 떠나는 순간에 빠진다. 그 전에 끊기면(몽타주 중단, 사망) 에너지는 그대로이고 물건은 그 자리에서 떨어진다.
- 조준이 취소되면(창 포커스를 잃는 등) 던지지 않고 물건은 그 자리에서 떨어진다. 놓은 곳이 벽이나 탁자 안이거나 물건이 거의 움직이지 않았으면 원래 자리로 돌아간다.
- 궤적: **총알처럼 직선**으로 던진다. 날아가는 동안 중력이 없어(`FlightGravityScale` 0) 손에서 가운데 점이 가리키는 곳까지 곧게 날아가 물건 옆면이 그 점에 닿는다. 아무것에도 닿지 않는 조준(하늘)은 100 m 앞 점으로 날아간다. 중력을 0보다 크게 주면 그 점을 지나는 낮은 포물선이 된다. 목표는 우클릭을 뗀 순간이 아니라 물건이 손을 떠나는 순간의 점이다. 그래서 가운데 점도 물건이 손을 떠날 때까지 보인다. 물건이 아직 끌려오는 중에 놓으면 남은 끌어오기가 최대 2배 빨라지고, 손을 떠나는 순간 물건이 있던 자리에서 그 점으로 곧게 날아간다(손 앞으로 순간이동하지 않는다). 닿지 않는 목표는 그쪽으로 곧게 던진다(`ARThrow::LaunchToward`).
- 미리보기와 실제 물건은 같은 출발점, 같은 발사 속도, 같은 충돌(물건의 구 반경, WorldDynamic 채널 스윕)을 쓴다.
- 던지기는 공격 중, 파쿠르 중, 사망 상태면 시작하지 않는다. 던지는 동안은 `State.Throwing` 태그가 붙는다. 조준 중에는 달리기가 되지 않는다.
- 놓여 있는 물건은 충돌이 없다. 플레이어가 그대로 지나간다.

## 구조

| 파일 | 역할 |
|---|---|
| `Core/ARThrow.h` | 엔진 없이 테스트하는 순수 규칙: `PointAt`, `SolveLaunch`(낮은 포물선), `LaunchToward`(사거리 밖은 목표 쪽으로 곧게), `SamplePath` |
| `Throw/ARThrowComponent` | 가까운 물건 고르기, 손으로 끌어오기, 조준(들기 몽타주 재생·반복·정지), 궤적 미리보기, 발사. 물건을 들고 있거나 조준 중일 때만 Tick |
| `Throw/ARThrowable` | 물건 하나. 놓여 있음 → 들림 → 날아감 → 부서짐. 부서질 때 소음과 피해 |
| `Throw/ARThrowStyle` | 던지기 방식 하나(데이터 에셋): 들기 시작·들기 유지 몽타주, 놓기 상체·서서 몽타주, 조준 중 위치, 놓는 시간과 위치. 장착이 없으면 클래스 기본값(밀기의 시간과 위치, 애니메이션 없음) |
| `GAS/ARGA_Throw` | 던지기 어빌리티: 막는 태그, 에너지 비용, 장착한 방식의 몽타주 재생, 놓는 시점에 발사. 방식 목록(`Styles`)을 들고, 주어질 때 첫 방식을 장착한다 |
| `GAS/ARGameplayAbility` | 어빌리티 공통 에너지 비용(`EnergyCost`): 모자라면 시작 못 함, 확정할 때 차감 |
| `Character/ARPlayerCharacter` | 조준 입력(누름, 뗌, 취소), 조준 카메라, 몸 방향(`UpdateFacing`: 락온이나 조준 중이면 카메라 방향), 콘솔 명령 `ARThrowAt X Y Z`, `ARThrowStyle N`(방식 N 장착) |
| `Tools/DemoMap/build_l_demo.py` | 시연 맵(`L_Demo`)의 병 4개와 상자 6개 배치. `crates` 인자를 주면 상자만 다시 놓는다 |

방식 에셋: `/Game/Blueprints/Abilities/ThrowStyles/`의 `DA_ThrowStyle_Push`(0번, 한 손 밀기)와 `DA_ThrowStyle_TwoHand`(1번, 두 손). `BP_GA_Throw`의 `Styles`에 이 순서로 들어 있다.
에셋(공개 레포에서 제외, `/Game/Animations/Throw/`): 밀기 방식의 들기 `AM_Throw_Telekinesis_LaunchStart`/`_LaunchHold`(Paragon Yin `Q_Targeting_Intro`/`Q_Targeting_Loop`, [ADR-14](decisions.md); 예전 `AM_Throw_Telekinesis_HoldStart`/`_Hold`는 남아 있지만 쓰지 않는다), 두 손 방식의 들기 `AM_Throw_TwoHand_HoldStart`/`_Hold`와 놓기 `AM_Throw_TwoHand_Fire`/`_Fire_Standing`(TwinBlast `ChargeBlast_Start`/`Idle`/`Fire`). 염력 투척 몽타주 `AM_Throw_Telekinesis`(UpperBody 슬롯)와 서서 던질 때의 `AM_Throw_Telekinesis_Standing`(DefaultSlot, 같은 클립, 원본 Paragon Phase `Primary_Attack_B_Medium`), 데이터 전용 `BP_GA_Throw`. 예전 `AM_Throw_Overhand`는 남아 있지만 쓰지 않는다([ADR-9](decisions.md)).
맵에 놓인 물건의 위치는 루트 컴포넌트 이름 `Trigger` 아래에 저장돼 있다. 이 이름을 바꾸면 놓인 물건이 모두 원점으로 간다.

## 검증

| 방법 | 내용 | 마지막 결과 |
|---|---|---|
| 자동 테스트 (순수 규칙) | `ActionRoguelike.Throw.PointAt`, `SolveLaunch`, `Unreachable`, `StraightUp`, `SamplePath`, `LaunchToward` | 2026-12-13 전체 106/106 통과 |
| 자동 테스트 (테스트 월드) | `PullsNearestInSight`(가장 가까운 것, 거리 밖, 벽 뒤, 내려놓기, 벽 너머의 놓는 위치는 벽 앞으로), `AimMovesCameraAndFacesIt`(조준하면 카메라가 다가오고 몸이 카메라를 봄, 끝나면 복귀), `LaunchCostsEnergyAndKeepsCrouch`(비용 25, 놓는 순간 차감, 에너지 부족), `BottleFollowsArcAndBreaks`, `HitDamagesHostileOnly` | 위와 같은 실행에서 통과 |
| 헤드리스 PIE (잠입 맵) | 실제 플레이어로 `ARThrowAt` 실행: 물건이 손 쪽으로 오고, 에너지 100 → 75 → 100, 물건 10개 → 9개 | 2026-12-13 확인 |
| 맵 다시 읽기 | 두 번째 실행에서 병 4개와 상자 6개의 위치, 메시, 반경, 피해를 읽음 | 2026-12-13 확인 |
| 헤드리스 PIE (서서 / 서다가 걷기 / 걸으며) | 서서: 몸 전체 몽타주만, 왼발이 32 cm 앞. 0.4초에 걷기: 0.41초에 상체 몽타주로 넘어감. 걸으며: 상체 몽타주만. 세 경우 모두 0.2초에 발사 | 2026-12-18 확인 |
| 헤드리스 PIE (염력 동작) | `ARThrowAt` 3회: 몽타주 재생, 놓는 순간 왼손 (67~68, -4~-6, 53), 물건과 손목 거리 15~16 cm | 2026-12-18 확인 |
| 눈으로 확인 | 끌려오는 모습, 던지는 동작, 궤적 미리보기 | 개발자 확인이 남음 |

## 남은 일

- 능력을 쓸 때 총을 넣고 두 손으로 쓰는 흐름(총 넣기 → 능력 → 총 꺼내기)은 아직 없다. 지금 동작은 왼손으로 밀어 날리는 클립 하나다.
- 물건이 끌려올 때 벽을 통과한다(시작할 때만 가로막힘을 본다).
- 놓여 있는 물건에 충돌이 없어서 상자를 그대로 지나간다. 물리 물체로 바꾸면 파쿠르 판정과 함께 봐야 한다.
- 맞은 적은 밀려나고 1초 동안 굳는다. 그동안 재생할 동작(`StunMontage`)은 공개 레포에 없다.
- 조준 카메라의 거리와 치우침 값이 보기에 맞는지는 개발자 확인이 남았다. 물건이 없으면 조준 자체가 시작되지 않는다.
