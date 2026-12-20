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

## 이펙트 텍스처 (`Content/VFX/Throw/Textures`)

Kenney Particle Pack(https://kenney.nl/assets/particle-pack)의 CC0 자산입니다. "PNG (Transparent)" 폴더의 512x512 이미지를 그대로 가져왔습니다.

| 자산 | 원본 파일 |
|---|---|
| `T_Throw_Dust` | `smoke_02.png` |
| `T_Throw_Debris` | `dirt_01.png` |
| `T_Throw_Aura` | `twirl_02.png` |

Niagara 시스템(`NS_Throw_Impact`, `NS_Throw_HoldAura`)은 엔진 기본 템플릿(DefaultSystem, OmnidirectionalBurst, Fountain)에서 만들었습니다.
