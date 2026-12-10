// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GizmoDebugCustomization.h"

#include "TransformGizmoEditorSettings.h"

FGizmoDebugSettingsCustomization::FGizmoDebugSettingsCustomization()
{
	CVarDebugDraw = MakeShared<TCVarToggle<bool>>(TEXT("Gizmos.DebugDraw"));
	IsPropertyEnabledAttribute = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateRaw(this, &FGizmoDebugSettingsCustomization::IsPropertyEnabled));
}

FName FGizmoDebugSettingsCustomization::GetTargetPropertyName() const
{
	return GET_MEMBER_NAME_CHECKED(FGizmosParameters, Debug);
}

FName FGizmoDebugSettingsCustomization::GetTargetCategoryName() const
{
	static FLazyName CategoryName(TEXT("Debug"));
	return CategoryName;
}

const UScriptStruct* FGizmoDebugSettingsCustomization::GetTargetStructType() const
{
	static const UScriptStruct* StructType = FGizmoDebugSettings::StaticStruct();
	return StructType;
}

const void* FGizmoDebugSettingsCustomization::GetDefaultValue() const
{
	return &DefaultSettings;
}

bool FGizmoDebugSettingsCustomization::IsPropertyEnabled() const
{
	return CVarDebugDraw.IsValid() && CVarDebugDraw->GetValue();
}
