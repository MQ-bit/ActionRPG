// Copyright Epic Games, Inc. All Rights Reserved.

#include "Throw/ARThrowShakes.h"

#include "Shakes/WaveOscillatorCameraShakePattern.h"

namespace
{
	/** UCameraShakeBase creates its root pattern as an empty "RootShakePattern" slot; this fills it with a wave oscillator. */
	const FObjectInitializer& WithWave(const FObjectInitializer& ObjectInitializer)
	{
		return ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern"));
	}

	UWaveOscillatorCameraShakePattern* SetUpWave(const UCameraShakeBase* Shake, float Duration, float BlendOutTime, float Frequency)
	{
		UWaveOscillatorCameraShakePattern* Wave = CastChecked<UWaveOscillatorCameraShakePattern>(Shake->GetRootShakePattern());
		Wave->Duration = Duration;
		Wave->BlendInTime = 0.f;
		Wave->BlendOutTime = BlendOutTime;
		// The pattern starts as location-only (rotation multiplier 0).
		Wave->RotationAmplitudeMultiplier = 1.f;
		for (FWaveOscillator* Axis : { &Wave->X, &Wave->Y, &Wave->Z, &Wave->Pitch, &Wave->Yaw, &Wave->Roll, &Wave->FOV })
		{
			Axis->Amplitude = 0.f;
			Axis->Frequency = Frequency;
		}
		return Wave;
	}
}

UARThrowReleaseShake::UARThrowReleaseShake(const FObjectInitializer& ObjectInitializer)
	: Super(WithWave(ObjectInitializer))
{
	bSingleInstance = true;
	// Half a 4 Hz wave from zero, faded out: one kick up, then back.
	UWaveOscillatorCameraShakePattern* Wave = SetUpWave(this, 0.2f, 0.12f, 4.f);
	Wave->Pitch.Amplitude = 1.2f;
	Wave->Pitch.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
}

UARThrowEnemyHitShake::UARThrowEnemyHitShake(const FObjectInitializer& ObjectInitializer)
	: Super(WithWave(ObjectInitializer))
{
	UWaveOscillatorCameraShakePattern* Wave = SetUpWave(this, 0.35f, 0.25f, 18.f);
	Wave->Pitch.Amplitude = 1.5f;
	Wave->Yaw.Amplitude = 1.f;
	Wave->Roll.Amplitude = 0.8f;
	Wave->Z.Amplitude = 2.f;
}

UARThrowSurfaceHitShake::UARThrowSurfaceHitShake(const FObjectInitializer& ObjectInitializer)
	: Super(WithWave(ObjectInitializer))
{
	UWaveOscillatorCameraShakePattern* Wave = SetUpWave(this, 0.2f, 0.15f, 16.f);
	Wave->Pitch.Amplitude = 0.4f;
	Wave->Yaw.Amplitude = 0.3f;
}
