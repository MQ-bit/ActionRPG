// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARRiseWarp.h"

FTransform UARRiseWarp::ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds)
{
	FVector Translation = InRootMotion.GetTranslation();
	Translation.Z = Super::ProcessRootMotion(InRootMotion, DeltaSeconds).GetTranslation().Z;
	FTransform Risen = InRootMotion;
	Risen.SetTranslation(Translation);
	return Risen;
}
