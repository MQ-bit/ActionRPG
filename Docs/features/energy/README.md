# 에너지 (Energy)

기준일 2026-12-13. 이 문서는 지금 코드가 하는 일을 적는다. 왜 이렇게 만들었는지는 [decisions.md](decisions.md)에 적었다.

## 하는 일

- 캐릭터는 에너지를 가진다. 능력과 클로킹이 쓸 자원이다. 지금은 끌어와 던지기가 25를 쓴다([../throw/](../throw/)).
- 에너지를 쓴 뒤 일정 시간 동안 더 쓰지 않으면 저절로 찬다. 충전 중에 다시 쓰면 그 시간만큼 다시 기다린다.
- 플레이어 화면 위 가운데에 막대로 보인다.

## 규칙과 수치

| 항목 | 값 | 자리 |
|---|---|---|
| 최대 에너지 | 100 | `UARAttributeSet::MaxEnergy` |
| 충전 대기 | 1.5초 | `AARCharacterBase::EnergyRegenDelay` |
| 충전 속도 | 초당 25 (0.1초마다 2.5) | `EnergyRegenPerSecond`, `UARGE_EnergyRegen::PeriodSeconds` |
| 막대 | 위 가운데, 260 x 8, 위에서 48 | `UAREnergyBarWidget::BuildTree` |

- 에너지는 0과 최대값 사이로 잘린다. 남은 것보다 많이 쓰면 0에서 멈춘다.
- 에너지는 Gameplay Effect로만 바뀐다. 양은 SetByCaller 태그 `Data.Energy`로 넘긴다(음수 = 소모).
- 가득 차면 충전 효과를 지운다. 가만히 있을 때는 도는 것이 없다.

## 구조

| 파일 | 역할 |
|---|---|
| `GAS/ARAttributeSet` | `Energy`, `MaxEnergy` 속성, 범위 자르기, `OnEnergyChanged` 알림 |
| `GAS/ARGE_Energy` | `UARGE_EnergyChange`(즉시 변경), `UARGE_EnergyRegen`(0.1초 주기 충전) |
| `Character/ARCharacterBase` | 에너지가 줄면 충전을 멈추고 대기 타이머를 다시 건다. 대기가 끝나면 충전 효과를 건다 |
| `UI/AREnergyBarWidget` | 화면 위 막대. 코드로 만들어서 위젯 에셋이 없다 |
| `Character/ARPlayerCharacter` | 시작할 때 막대를 만들어 화면에 붙인다 |
| `GAS/ARGameplayAbility` | 어빌리티 공통 비용 `EnergyCost`: 에너지가 모자라면 시작하지 못하고, 확정할 때 차감한다 |

## 검증

| 방법 | 내용 | 마지막 결과 |
|---|---|---|
| 자동 테스트 (속성) | `ActionRoguelike.GAS.Energy.Clamp`: 기본값과 범위 | 2026-12-13 전체 105/105 통과 |
| 자동 테스트 (테스트 월드) | `RefillsAfterDelay`: 대기 중에는 그대로, 대기 뒤 충전, 가득 차면 효과 제거, 초과 소모는 0. `SpendRestartsDelay`: 충전 중 소모는 대기를 다시 건다 | 위와 같은 실행에서 통과 |
| 파쿠르 모션 회귀 | 캐릭터 코드를 바꿨으므로 실행 | 2026-12-13 31/31 통과 |
| 눈으로 확인 | 잠입 맵에서 막대가 위 가운데에 보이는지 게임 창을 찍어 확인 | 보임. 굵기와 색은 개발자 판단이 남음 |

## 남은 일

- 막대가 줄고 차는 모습이 보기에 맞는지는 개발자 확인이 남았다.
- 에너지가 모자라 능력을 못 쓸 때 알려 주는 표시가 없다.
