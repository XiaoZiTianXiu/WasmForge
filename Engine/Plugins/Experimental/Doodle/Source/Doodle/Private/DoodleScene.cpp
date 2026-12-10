// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleScene.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"

namespace UE::Doodle
{

FGuid FDoodleScene::GetGeometryChangeId() const
{
	return GeometryChangeId.IsValid()
		? GeometryChangeId
		: ChangeId;
}

FGuid FDoodleScene::GetEraseChangeId() const
{
	return EraseChangeId.IsValid()
		? EraseChangeId
		: ChangeId;
}

FGuid FDoodleScene::GetTransformChangeId() const
{
	return TransformChangeId.IsValid()
		? TransformChangeId
		: ChangeId;
}

void FDoodleScene::MarkDirty(ESceneChangeType InChangeType)
{
	if (InChangeType == ESceneChangeType::None)
	{
		return;
	}

	GeometryChangeId = GetGeometryChangeId();
	EraseChangeId = GetEraseChangeId();
	TransformChangeId = GetTransformChangeId();
	ChangeId = FGuid::NewGuid();

	if (EnumHasAnyFlags(InChangeType, ESceneChangeType::Geometry))
	{
		GeometryChangeId = ChangeId;
	}

	if (EnumHasAnyFlags(InChangeType, ESceneChangeType::Erase))
	{
		EraseChangeId = ChangeId;
	}

	if (EnumHasAnyFlags(InChangeType, ESceneChangeType::Transform))
	{
		TransformChangeId = ChangeId;
	}
}

SIZE_T FDoodleScene::GetAllocatedSize() const
{
	return Lines.GetAllocatedSize()
		+ FreeLines.GetAllocatedSize()
		+ Lassos.GetAllocatedSize()
		+ Ellipses.GetAllocatedSize()
		+ Rectangles.GetAllocatedSize()
		+ Triangles.GetAllocatedSize()
		+ Arrows.GetAllocatedSize()
		+ Erasers.GetAllocatedSize();
}

const FDoodleScene& UDoodleSceneObject::GetScene() const
{
	return Scene;
}

FDoodleScene& UDoodleSceneObject::GetSceneMutable()
{
	return Scene;
}

void UDoodleSceneObject::SetGlobalOpacity(float InGlobalOpacity)
{
	GlobalOpacity = FMath::Clamp(InGlobalOpacity, 0.f, 1.f);
}

bool UDoodleSceneObject::IsEditorOnly() const
{
	return true;
}

FName UDoodleSceneObject::GetGlobalOpacityPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UDoodleSceneObject, GlobalOpacity);
}

} // UE::Doodle
