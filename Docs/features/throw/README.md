# 유인 투척 (Decoy Throw)

기준일 2026-12-09. 이 문서는 지금 코드가 하는 일을 적는다. 왜 이렇게 만들었는지는 [decisions.md](decisions.md)에 결정마다 적었다.
옛 설계 문서(`Docs/plans/s4-decoy-throw-design.md`)는 당시 기록으로 남기고, 지금과 다르면 이 문서를 따른다.

## 하는 일

- 바닥의 병 위를 지나가면 자동으로 줍는다. 최대 3개까지 들고, 다 들고 있으면 병을 그대로 둔다.
- 조준 키를 누르는 동안 카메라 가운데가 가리키는 지점까지의 궤적을 작은 구로 보여 준다. 착지점에는 큰 구를 그린다.
- 키를 떼면 그 지점으로 병을 던진다. 몸이 던지는 방향으로 돈다.
- 병이 처음 닿은 곳에서 깨지며 소음이 난다. 그 소리를 들은 적이 그 자리로 조사하러 간다. 적이 소리를 듣고 움직이는 쪽은 [../stealth/](../stealth/)에 적었다.
- 웅크린 채 던질 수 있고, 던져도 일어서지 않는다. 걸으며 던지면 다리는 계속 걷는다(상체에만 재생).

## 규칙과 수치

| 항목 | 값 | 자리 |
|---|---|---|
| 최대 개수 | 3 | `UARThrowComponent::MaxCount` |
| 던지는 속력 | 1500 cm/s | `UARThrowComponent::ThrowSpeed` |
| 조준 거리 | 5000 cm (카메라 가운데에서 Visibility 선) | `AimTraceDistance` |
| 놓는 위치 | 몸 중심에서 앞 40, 오른쪽 30, 위 65 cm (놓는 순간의 오른손) | `ReleaseOffset` |
| 놓는 시간 | 어빌리티 시작 뒤 `ReleaseDelaySeconds` (코드 기본 0.2초) | `UARGA_Throw` |
| 미리보기 | 0.05초 간격, 2.5초 앞까지 | `PreviewStepSeconds`, `PreviewSeconds` |
| 깨지는 소리 반경 | 1500 cm | `AARThrownBottle::NoiseRadius` |

- 궤적: 목표를 지나는 **낮은 포물선**으로 던진다. 1500 cm/s로 닿지 않는 목표는 같은 방향으로 45도(가장 멀리 가는 각도)로 던진다(`ARThrow::LaunchToward`).
- 미리보기와 실제 병은 같은 출발점, 같은 발사 속도, 같은 충돌(병의 구 반경, WorldDynamic 채널 스윕)을 쓴다. 그래서 미리보기의 착지점이 실제 착지점이다.
- 던지기는 병이 0개이거나 공격 중, 파쿠르 중, 사망 상태면 시작하지 않는다. 던지는 동안은 `State.Throwing` 태그가 붙는다.
- 조준 중에는 달리기가 되지 않는다. 조준이 취소되면(창 포커스를 잃는 등) 던지지 않고 조준만 끝낸다.
- 몽타주가 놓는 시간 전에 끊기면 병은 나가지 않고 개수도 그대로다.
- 병은 적에게 맞아도 피해를 주지 않는다. 소리만 난다. 소리를 낸 쪽은 던진 플레이어다.

## 구조

| 파일 | 역할 |
|---|---|
| `Core/ARThrow.h` | 엔진 없이 테스트하는 순수 규칙: `PointAt`, `SolveLaunch`(낮은 포물선), `LaunchToward`(사거리 밖은 45도), `SamplePath` |
| `Throw/ARThrowComponent` | 플레이어의 병 개수, 조준, 궤적 미리보기(조준 중에만 Tick), 병 생성 |
| `Throw/ARThrowable` | 레벨에 놓인 병. 지나가면 줍힌다 |
| `Throw/ARThrownBottle` | 날아가는 병. 처음 닿은 곳에서 소음을 알리고 사라진다 |
| `GAS/ARGA_Throw` | 던지기 어빌리티: 막는 태그, 몽타주 재생, 놓는 시점에 병 생성 |
| `Character/ARPlayerCharacter` | 조준 입력(누름, 뗌, 취소), 몸 방향, 콘솔 명령 `ARThrowAt X Y Z` |

에셋(공개 레포에서 제외): 투척 몽타주 `AM_Throw_Overhand`(UpperBody 슬롯), 데이터 전용 `BP_GA_Throw`.
`ABP_Unarmed`은 `spine_01`부터 UpperBody 슬롯을 섞는 Layered blend per bone을 가진다.

## 검증

| 방법 | 내용 | 마지막 결과 |
|---|---|---|
| 자동 테스트 (순수 규칙) | `ActionRoguelike.Throw.PointAt`, `SolveLaunch`, `Unreachable`, `StraightUp`, `SamplePath`, `LaunchToward` | 2026-12-09 전체 96/96 통과 |
| 자동 테스트 (테스트 월드) | `ActionRoguelike.Throw.PickUpUpToThree`, `ThrowUsesOneAndKeepsCrouch`, `BottleFollowsArcAndBreaks`(궤적 일치와 착지 파손) | 위와 같은 실행에서 통과 |
| 눈으로 확인 | 개발자가 PIE에서 궤적 미리보기의 모양과 던지는 동작을 판단 | 남은 일 |

## 남은 일

- 병이 깨지는 효과음과 파편 효과가 없다.
- 놓는 위치가 손 뼈를 따라가지 않고 고정 오프셋이다. 다른 투척 클립으로 바꾸면 다시 재야 한다.
- 개발자의 PIE 최종 확인.
