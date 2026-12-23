# 전투 (Combat)

기준일 2026-12-23. 이 문서는 지금 코드가 하는 일을 적는다. 왜 이렇게 만들었는지는 [decisions.md](decisions.md)에 결정마다 적었다.
옛 설계 문서(`Docs/plans/lockon-design.md`)는 당시 기록으로 남기고, 지금과 다르면 이 문서를 따른다.

## 하는 일

- 맨손 콤보를 친다. 타격 프레임에 앞쪽 구 안의 적대 캐릭터가 피해를 입는다. 2026-12-16부터 적만 쓴다: 플레이어 공격 키(`IA_Attack`, 마우스 왼쪽)는 `IMC_Default`에서 뺐고, 콘솔 명령 `ARAttack`은 남아 있다(ADR-11).
- 플레이어는 스턴건으로 적을 잠깐 비틀거리게 한다. 마우스 왼쪽 버튼을 누르고 있으면 조준하고, 떼면 쏜다. 피해는 없다.
- 플레이어와 적이 같은 GAS 구조(어빌리티, 속성, 태그)를 쓴다. 적은 비헤이비어 트리가 같은 공격 어빌리티를 켠다.
- 체력이 0이 되면 죽는다. 적은 몇 초 뒤 사라지고, 플레이어가 죽으면 레벨이 다시 열린다.
- 락온 키로 가까운 적 하나를 잡으면 카메라와 몸이 그 적을 향하고, 적 머리 위에 표시가 뜬다.
- 체력 바: 플레이어는 화면 왼쪽 아래, 적은 머리 위.

범위 밖: 막기·받아치기, 근접 무기는 없다(무기는 2026-12-04에 뺐다).

## 규칙과 수치

### 공격 (`GAS/ARGA_BasicAttack`, `GAS/ARComboState.h`)

| 항목 | 값 |
|---|---|
| 콤보 | 몽타주를 차례로 재생한다. 단계 수는 `BP_GA_BasicAttack`의 `ComboMontages` 개수 |
| 입력 창 | 타격 프레임(`Event.Attack.Hit`) 뒤에 열린다. 그 전에 누른 입력은 버린다 |
| 다음 단계 | 창 안에서 누르면 예약되고, 지금 몽타주가 빠지기 시작할 때 이어진다. 빠지는 중에 누르면 바로 이어진다 |
| 피해 | 20 (기본값), `GE_Damage`의 SetByCaller `Data.Damage` |
| 타격 범위 | 몸 앞 150 cm를 중심으로 반지름 100 cm 구, 폰 채널. 한 번에 한 대상은 한 번만 맞는다 |
| 대상 | 적대 팀이고 ASC가 있는 액터만 맞는다. 적끼리는 서로 맞지 않는다 |
| 막힘 | 파쿠르 중(`State.Parkouring`), 던지기 중(`State.Throwing`)에는 시작하지 않는다. 공격 중에는 `State.Attacking`이 붙는다 |

### 스턴건 (`GAS/ARGA_StunGun`, 2026-12-23)

| 항목 | 값 |
|---|---|
| 조작 | 마우스 왼쪽(`IA_Fire`)을 누르는 동안 조준, 떼면 발사. 콘솔 명령 `ARFire 1`, `ARFire 0`도 같은 경로다 |
| 총 꺼내기 | 총을 넣은 채 눌러도 꺼내면서 조준한다. 짧게 눌러도 0.2초 동안 총을 든 뒤에 쏜다 |
| 맞으면 | 적대 캐릭터가 1초 비틀거린다. 체력은 줄지 않는다. 적은 총을 쏜 자리를 수색한다 |
| 사거리 | 800 cm. 처음 부딪힌 것에서 멈추므로 벽 뒤나 같은 편 뒤의 적은 맞지 않는다 |
| 충전 | 한 발. 쏘면 4초 동안 다시 찬다. 빗나가도 쓴다. 충전 중에도 조준은 되지만 쏘지 못한다. 능력 에너지와는 관계없다 |
| 소음 | 400 cm |
| 조준 중 | 카메라, 가운데 점, 몸 방향은 던지기 조준과 같다. 스프린트는 멈추고 걷기, 조깅, 웅크리기는 된다. 쏜 뒤 0.35초 동안 조준 화면이 남는다 |
| 쏘지 않고 끝내기 | 마우스 오른쪽(물건 끌어오기), `1`(총 넣기), 큰 착지, 파쿠르, 비틀거림, 사망 |
| 시작 못 함 | 몸이 바쁠 때(공격, 파쿠르, 슬라이드, 물건을 끌어오거나 들고 있을 때, 던지는 중, 큰 착지) |

쏘는 선은 두 번 잰다. 먼저 카메라 가운데가 가리키는 곳을 찾고, 어깨 높이에서 그곳으로 반지름 5 cm 구를 보낸다. 카메라와 등 사이에 있는 것은 조준 대상으로 치지 않는다.
구조와 반동 클립의 이유는 [decisions.md](decisions.md) ADR-15, ADR-16.

### 체력과 사망 (`GAS/ARAttributeSet`, `Character/ARCharacterBase`, `Core/ARGameMode`)

- `Health`, `MaxHealth` 모두 100에서 시작한다. `Health`는 현재값과 기본값 모두 0~`MaxHealth`로 자른다.
- `Health`가 0이 되면 한 번만 죽는다:
  - `State.Dead`를 붙이고 모든 어빌리티를 취소한다.
  - 이동을 끄고 캡슐 충돌을 끈다. `DeathMontage`가 있으면 재생한다.
  - 적은 AI 컨트롤러에서 떨어진다. 사망 0.2초 뒤(`DeathRagdollDelay`) 래그돌로 바뀌어 바닥에 눕고, 4초 뒤 사라진다.
  - 플레이어는 컨트롤러를 유지한 채 입력만 막히고, 3초 뒤 레벨이 다시 열린다.

### 팀 (`Core/ARTeam.h`)

- 플레이어 0, 적 1, 팀 없음 255. 서로 다른 팀이면 적대다. 팀이 없으면 누구와도 적대가 아니다.

### 적의 공격 (`AI/BTService_ARUpdateTargetDistance`, `AI/BTTask_ARActivateAbilityByTag`)

- 서비스가 타깃까지의 수평 거리를 블랙보드에 쓰고, 200 cm 안이면 공격 범위로 표시한다.
- 태스크가 태그로 어빌리티를 켜고, 어빌리티가 끝날 때 끝난다(정상 종료 성공, 취소·시작 실패 실패). 태스크가 중단되면 어빌리티를 취소한다.
- 순찰, 경계, 소리 듣기는 [잠입](../stealth/) 문서에 있다.
- 적은 길을 따라갈 때 속도를 바로 넣지 않고 가속도로 움직인다(`bUseAccelerationForPaths`, 2026-12-22). 걷기·달리기 애니메이션이 가속도를 보고 켜지기 때문이다. 이유는 [decisions.md](decisions.md) ADR-14.

### 겉모습 (`Character/ARCharacterBase`, 2026-12-21)

- 캐릭터 Blueprint의 `FollowerMeshes`에 넣은 메시(옷, 장비)가 몸 메시에 붙어 몸의 포즈를 그대로 따라간다. 비어 있으면 몸만 보인다. 이유는 [decisions.md](decisions.md) ADR-12.
- 플레이어 카메라가 가까운 적을 숨길 때 옷도 같이 숨는다(몸 메시의 자식이라서).
- 플레이어도 같은 목록을 쓴다(2026-12-22). 다른 몸으로 바꿔 입힐 때는 `HiddenMaterialSlots`에 원래 몸의 재질 슬롯을 모두 넣는다. 실행 중에만 숨기므로 에디터에서는 두 몸이 겹쳐 보인다. 시험용 `BP_PlayerCharacter_CoreC`는 저장소에서 뺀 팩을 가리켜 저장소에 없다.
- 적 변형 Blueprint는 `Content/Blueprints/Enemy/Variants/`에 있고 저장소에는 없다. 저장소에서 뺀 에셋 팩(Zombie Lite, Quantum, Tactical Soldier Outfit, Bubba The Handyman, Zombie Female: Nurse)의 메시를 가리키기 때문이다.

| 변형 | 몸 메시 | 따라가는 메시 |
|---|---|---|
| `BP_Enemy_Zombie` | 좀비 전신 | 없음 |
| `BP_Enemy_ZombieCivilian` | 좀비 머리 | 좀비 팔 2, 셔츠, 바지 |
| `BP_Enemy_ZombieVest` | 좀비 전신 | 바지, 방탄조끼 |
| `BP_Enemy_ZombieSoldier` | 좀비 전신 | 셔츠, 바지, 방탄조끼, 파우치, 권총집, 등 패치 |
| `BP_Enemy_ZombieWorker` | 정비공 전신 | 없음 |
| `BP_Enemy_ZombieNurse` | 간호사 전신 | 없음 |
| `BP_Enemy_Soldier` | 군인 전신(감염 안 됨) | 없음 |
| `BP_Enemy_SoldierTactical` | 군인 머리(감염 안 됨) | 전술 군인 복장, 헬멧 |

셔츠만 입는 변형은 몸통 메시를 쓰지 않는다. 전신 메시 위에 셔츠만 입히면 등 쪽 피부가 셔츠를 뚫고 나온다.
좀비 피부는 팩의 흰 피부가 사실적인 옷과 어울리지 않아 잿빛으로 색을 바꾼 텍스처를 쓴다(2026-12-22). 팩 원본은 고치지 않았다.
정비공 좀비는 Zombie Lite의 물리 에셋을 쓴다(2026-12-22). 팩에 든 물리 에셋을 쓰면 죽을 때 몸이 25 cm쯤 떠오르고, Quantum의 물리 에셋을 쓰면 좀비 동작처럼 허리를 숙인 채 죽을 때 머리가 21 cm 튄다. 지금은 6 cm다.
간호사 좀비의 몸은 팩의 복사본이고, 마네킹 스켈레톤 복사본에 연결해 쓴다(2026-12-22). 팩의 스켈레톤으로 우리 동작을 재생하면 뼈 길이 비율이 달라 팔이 S자로 휘고, 기본 자세의 팔 각도가 달라 팔이 벌어진다. 복사본은 뼈 이동 방식(Translation Retargeting)이 `Skeleton`이다. 물리 에셋은 정비공과 같다.
간호사 좀비의 피부, 눈, 수술복은 다른 좀비의 화풍에 맞춰 다시 칠했고, 이마를 덮던 앞머리 조각은 메시에서 뺐다. 팩 원본은 고치지 않았다.

좀비 변형 6종은 군인과 다른 전용 동작을 쓴다(2026-12-22). 클립은 저장소에서 뺀 Zombie Animation Pack의 복사본이라 저장소에는 없다.

좀비는 빠른 종류와 느린 종류로 나뉜다. 멀리서도 옷, 피, 자세로 구별된다.

| 항목 | 빠른 좀비 | 느린 좀비 |
|---|---|---|
| 변형 | 전신, 셔츠, 간호사 | 조끼, 군장, 정비공 |
| 겉모습 | 얇은 옷, 입 주변과 몸이 피투성이 | 두꺼운 옷과 장비, 잿빛 피부 |
| 순찰(초속 70 cm) | 팔을 늘어뜨리고 숙여 걷는다 | 팔을 앞으로 뻗고 걷는다 |
| 추격 | 초속 550 cm. 조깅(450)으로는 잡히고 스프린트(650)로 벗어난다 | 초속 220 cm. 걷기(300)로도 벗어난다 |
| 속도를 정하는 곳 | `BP_AIController_ZombieFast` | `BP_AIController_Zombie` |

공격은 둘 다 두 팔로 붙잡기다. 시작 0.73초 뒤 피해가 들어간다. 원본보다 30 cm 더 내딛고, 끝에 발을 모으는 걸음을 넣었다. 값은 `BP_GA_ZombieMelee`에 있다.
달리기 클립은 바닥을 보고 달려서 복사본의 등과 고개를 세웠다. 컨트롤러와 공격 모두 값만 바꾼 Blueprint다.

### 락온 (`Core/ARLockOn.h`, `Character/ARLockOnComponent`)

| 항목 | 값 |
|---|---|
| 고르기 | 살아 있고 보이는 적대 적 가운데, 카메라 앞 ±60도(수평 기준), 1200 cm 안에서 가장 가까운 적. 1 cm 안의 동률은 더 정면인 쪽 |
| 보이는지 | 플레이어에서 적까지 시야 트레이스. 벽 뒤의 가까운 적은 고르지 않는다 |
| 유지 중 | 컨트롤러가 타깃 쪽으로 초당 360도까지 돈다. 피치는 ±30도. 몸은 컨트롤러를 따라 옆걸음한다. 시점 입력은 무시한다 |
| 풀림 | 타깃 사망·소멸, 1440 cm(1200의 1.2배) 초과, 1초 넘게 가려짐, 플레이어 사망, 컨트롤러 없음, 파쿠르 시작 |
| 못 잡음 | 파쿠르 중, 죽은 뒤 |
| 표시 | 적 머리 위의 빨간 삼각형. 위젯은 코드로 그린다(`UARLockOnMarkerWidget`) |
| 태그 | 락온 중 `State.LockedOn` |

풀 때는 이동 설정(`bOrientRotationToMovement`, `bUseControllerDesiredRotation`)을 락온 전 값으로 되돌린다.
락온 중에는 달리기(스프린트)가 켜지지 않는다.

## 구조

| 파일 | 역할 |
|---|---|
| `GAS/ARAbilitySystemComponent` | 입력 태그로 어빌리티를 켜거나, 이미 켜져 있으면 입력을 넘긴다 |
| `GAS/ARGameplayAbility` | 어빌리티 기반. `InputTag` 하나를 가진다 |
| `GAS/ARAttributeSet` | `Health`, `MaxHealth`, 값 자르기, 체력 변화 델리게이트 |
| `GAS/ARGameplayTags` | 네이티브 태그를 한곳에 정의한다 |
| `GAS/ARGE_Damage` | 즉시 체력 변경 이펙트(SetByCaller) |
| `GAS/ARGA_BasicAttack`, `GAS/ARComboState.h` | 콤보 어빌리티와, 엔진 없이 테스트하는 콤보 상태 |
| `GAS/ARGA_StunGun`, `GAS/ARGE_StunGunCooldown` | 스턴건의 조준과 발사, 충전 시간 이펙트(SetByCaller `Data.Cooldown`, 태그 `Cooldown.StunGun`) |
| `GAS/ARAnimNotify_AttackHit` | 몽타주의 타격 프레임에서 `Event.Attack.Hit`를 보낸다 |
| `Character/ARCharacterBase` | 플레이어와 적의 공통 기반: ASC와 속성 소유, 팀, 사망, 몸을 따라가는 옷 메시 |
| `Core/ARGameMode` | 플레이어 사망 뒤 레벨 재시작 |
| `Core/ARTeam.h` | 팀 번호와 적대 규칙 |
| `AI/BTService_ARUpdateTargetDistance`, `AI/BTTask_ARActivateAbilityByTag` | 적이 거리를 보고 공격 어빌리티를 켠다 |
| `Core/ARLockOn.h`, `Character/ARLockOnComponent` | 락온의 순수 규칙과, 월드 조회·회전·정리를 맡는 컴포넌트 |
| `UI/ARHealthBarWidget`, `UI/ARLockOnMarkerWidget` | 체력 바(로직은 C++, UMG는 `HealthBar` 진행 바 배치만), 락온 표시 |

데이터 전용 Blueprint: `BP_GA_BasicAttack`(몽타주, 피해 이펙트), `BP_GA_EnemyMelee`, `BP_PlayerCharacter`, `BP_Enemy`(능력 목록, 팀, 위젯 클래스, 비헤이비어 트리).

## 검증

| 방법 | 내용 | 마지막 결과 (2026-12-09) |
|---|---|---|
| 자동 테스트 | `ActionRoguelike.Combo.*`(콤보 상태 10), `GAS.AttributeSet.*`, `GAS.Integration.*`, `Combat.*`, `Team.*`, `UI.HealthPercent`, `LockOn.*`(순수 규칙과 테스트 월드의 컴포넌트) | 전체 96/96 통과 |
| 자동 테스트 (2026-12-23) | `StunGun.*` 5개: 비틀거림·충전·수색 위치, 벽·사거리·같은 편, 짧게 누르기와 취소, 카메라·스프린트, 쏜 직후 다시 누르기와 던지기 | 전체 145/145 통과 |
| 스턴건 측정 (2026-12-23) | 헤드리스 PIE, `L_ZombieMotion`(저장소에 없는 맵). 서서, 조깅하며, 웅크려서 좀비를 쏜다 | 세 자세 모두 맞고 1.00초 비틀거림. 조준부터 발사 뒤까지 손 높이 변화는 서서 2.2 cm, 웅크려서 2.1 cm |
| 눈으로 확인 | 개발자 PIE: 추적·공격·사망 반복(2026-11-07), 체력 바(2026-11-08) | 락온은 테스트만 통과, 느낌 확인은 남은 일 |

## 남은 일

- 스턴건: 등 뒤에서 맞으면 오래 기절하기(2단계), 가운데 점의 색과 전기 효과·소리(3단계). 지금은 충전 중인지, 맞을지 화면에 보이지 않는다.
- 스턴건: 개발자의 PIE 확인(조준 느낌, 반동 크기).
- 락온 중 공격하면 몸이 계속 타깃을 향한다. 어색하면 공격 중 회전을 멈출지 PIE로 정한다.
- 레벨 재시작(`ARGameMode`)을 확인하는 자동 테스트가 없다. 지금은 PIE로만 확인했다.
- `GameplayCueNotifyPaths`가 설정되지 않았다. 게임플레이 큐를 쓰기 시작하면 필요하다.
- 락온 대상 바꾸기, 게임패드 입력은 아직 없다.
