// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSceneChange.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Doodle
{

FSceneChange::FSceneChange(FDoodleScene&& InScene)
	: Scene(MoveTemp(InScene))
	, Size(sizeof(FSceneChange) + Scene.GetAllocatedSize())
{
}

TUniquePtr<FChange> FSceneChange::Execute(UObject* InObject)
{
	if (UDoodleSceneObject* const SceneObject = Cast<UDoodleSceneObject>(InObject))
	{
		Swap(Scene, SceneObject->GetSceneMutable());
	}
	return MakeUnique<FSceneChange>(MoveTemp(Scene));
}

FString FSceneChange::ToString() const
{
	return TEXT("Doodle Scene Change");
}

SIZE_T FSceneChange::GetSize() const
{
	return Size;
}

} // UE::Doodle
