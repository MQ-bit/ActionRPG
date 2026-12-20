// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ActionRoguelike : ModuleRules
{
	public ActionRoguelike(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		// Allow module-relative includes such as "Character/ARCharacterBase.h".
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "GameplayAbilities", "GameplayTags", "GameplayTasks", "AIModule", "NavigationSystem", "UMG", "GASP" });

		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "EngineCameras", "Niagara", "MotionWarping", "ControlRig", "RigVM", "AnimGraphRuntime", "AnimationCore" });

		// GASPAnimInstance.h (parent of UARGaspAnimInstance) includes foot placement, root offset and pose search node headers.
		PublicDependencyModuleNames.AddRange(new string[] { "AnimationWarpingRuntime", "PoseSearch" });

		// ARAnimAssetLibrary edits animation assets from editor Python.
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "AnimGraph", "BlueprintGraph", "Chooser", "PoseSearch" });
		}
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
