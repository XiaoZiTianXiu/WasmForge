// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialGraph/MaterialShaderValueTypeObject.h"
#include "Subsystems/MaterialShaderValueTypeSubsystem.h"
#include "Editor.h"

UMaterialShaderValueTypeObject* UMaterialShaderValueTypeObject::Get(UE::Shader::EValueType InType, bool bInIsHalf)
{
	check(IsInGameThread());

	if (InType == UE::Shader::EValueType::Void)
	{
		return nullptr;
	}

	if (!GEditor)
	{
		return nullptr;
	}

	UMaterialShaderValueTypeSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMaterialShaderValueTypeSubsystem>();
	if (!Subsystem)
	{
		return nullptr;
	}

	return Subsystem->GetOrCreate(InType, bInIsHalf);
}
