// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Tools/ControlRigPoseProjectSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigPoseProjectSettings)

UControlRigPoseProjectSettings::UControlRigPoseProjectSettings()
{
	FDirectoryPath RootSaveDir;
 	RootSaveDir.Path = TEXT("ControlRig/Pose");
	RootSaveDirs.Add(RootSaveDir);
}

TArray<FString> UControlRigPoseProjectSettings::GetAssetPaths() const
{
	TArray<FString> Paths;
	for (const FDirectoryPath& Path : RootSaveDirs)
	{
		Paths.Add(Path.Path);
	}
	return Paths;
}

