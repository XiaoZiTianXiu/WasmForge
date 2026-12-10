// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorGizmos/EditorTRSGizmo.h"
#include "GizmoCustomization.h"
#include "IPropertyTypeCustomization.h"

/** Details panel customization for FTransformGizmoInteraction, shown in the transform gizmo editor settings under the Interaction category. */
class FTransformGizmoInteractionCustomization
	: public FTransformGizmoEditorSettingsCustomizationBase
{
protected:
	virtual FName GetTargetPropertyName() const override;
	virtual FName GetTargetCategoryName() const override;
	virtual const UScriptStruct* GetTargetStructType() const override;
	virtual const void* GetDefaultValue() const override;

private:
	/** Default interaction settings used as the reference for reset-to-default. */
	FTransformGizmoInteraction DefaultInteraction;
};