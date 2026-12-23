# 외부 자산 출처

레포에 들어 있는 외부 자산과 그 라이선스입니다.

## 소리 (`Content/Audio/Throw`)

모두 Kenney(www.kenney.nl)의 CC0(퍼블릭 도메인, https://creativecommons.org/publicdomain/zero/1.0/) 자산입니다. 원본 ogg를 48kHz wav로 바꿔서 가져왔습니다.

| 자산 | 원본 파일 | 묶음 |
|---|---|---|
| `S_Throw_Pull` | `forceField_000.ogg` | Sci-Fi Sounds 1.0 (https://kenney.nl/assets/sci-fi-sounds) |
| `S_Throw_HoldLoop` | `spaceEngineLow_000.ogg` | Sci-Fi Sounds 1.0 |
| `S_Throw_Launch` | `lowFrequency_explosion_001.ogg` | Sci-Fi Sounds 1.0 |
| `S_Throw_Break` | `impactPlate_heavy_000.ogg` | Impact Sounds 1.0 (https://kenney.nl/assets/impact-sounds) |
| `S_Throw_HitEnemy` | `impactPunch_heavy_000.ogg` | Impact Sounds 1.0 |
| `S_Throw_Drop` | `impactGeneric_light_000.ogg` | Impact Sounds 1.0 |
| `S_Throw_Explode` | `explosionCrunch_002.ogg`와 `lowFrequency_explosion_000.ogg`를 겹침(44.1kHz) | Sci-Fi Sounds 1.0 |

## 소리 (`Content/Audio/StunGun`)

Kenney의 Sci-Fi Sounds 1.0(CC0) 소리를 고쳐서 만들었습니다.

| 자산 | 원본 파일 | 고친 것 |
|---|---|---|
| `S_StunGun_Fire` | `laserSmall_001.ogg`, `laserLarge_004.ogg` | 두 번째 소리의 900 Hz 아래를 깎아 겹침 |
| `S_StunGun_Ready` | `laserSmall_002.ogg` | 거꾸로 재생 |

## 애니메이션 (`Content/Animations/Enemy`)

Quaternius의 Universal Animation Library 1, 2(CC0, https://creativecommons.org/publicdomain/zero/1.0/) 클립을 마네킹으로 리타깃했습니다. 두 동작이 이어지도록 누운 위치와 팔을 맞췄습니다.

| 자산 | 원본 클립 | 묶음 |
|---|---|---|
| `A_Enemy_KnockedOut` | `Death01` | Universal Animation Library |
| `A_Enemy_GetUp` | `LayToIdle` | Universal Animation Library 2 |

## 이펙트 텍스처 (`Content/VFX/Throw/Textures`)

Kenney Particle Pack(https://kenney.nl/assets/particle-pack)의 CC0 자산입니다. "PNG (Transparent)" 폴더의 512x512 이미지를 그대로 가져왔습니다.

| 자산 | 원본 파일 |
|---|---|
| `T_Throw_Dust` | `smoke_02.png` |
| `T_Throw_Debris` | `dirt_01.png` |
| `T_Throw_Aura` | `twirl_02.png` |

Niagara 시스템(`NS_Throw_Impact`, `NS_Throw_HoldAura`)은 엔진 기본 템플릿(DefaultSystem, OmnidirectionalBurst, Fountain)에서 만들었습니다. `NS_Throw_Explosion`은 엔진 템플릿 SimpleExplosion을 그대로 복사했습니다. 스턴건의 `NS_StunGun_Bolt`와 `NS_StunGun_Sparks`(`Content/VFX/StunGun`)는 엔진 템플릿 DynamicBeam과 OmnidirectionalBurst에서 만들었습니다.

## 던지는 물건 (`Content/Props/Throwables`)

Poly Haven(https://polyhaven.com)의 CC0(퍼블릭 도메인) 모델입니다. 1k glTF를 받아 Blender에서 메시를 하나로 합치고, 부서질 조각(가까운 판자·통널끼리 묶은 덩어리)을 만든 뒤 가져왔습니다. 텍스처는 원본 그대로입니다.

| 자산 | 원본 모델 | 조각 수 |
|---|---|---|
| `SM_Throw_Crate` | Wooden Crate 01 (https://polyhaven.com/a/wooden_crate_01) | 6 |
| `SM_Throw_CrateLarge` | Wooden Crate 02 (https://polyhaven.com/a/wooden_crate_02) | 8 |
| `SM_Throw_Barrel` | Wine Barrel 01 (https://polyhaven.com/a/wine_barrel_01) | 10 |
| `SM_Throw_GasTank` | Small LPG Tank (https://polyhaven.com/a/small_lpg_tank) | 5 |