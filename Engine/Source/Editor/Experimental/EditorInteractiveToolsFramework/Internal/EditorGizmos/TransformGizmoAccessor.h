// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EditorGizmos/TransformGizmo.h"

#define UE_API EDITORINTERACTIVETOOLSFRAMEWORK_API

namespace UE::Editor::InteractiveToolsFramework
{
	/** Friended class to access UTransformGizmo internals, used externally. */
	struct FTransformGizmoAccessor
	{
		UE_API ETransformGizmoPartIdentifier GetLastHitPart(const UTransformGizmo& InGizmo) const;

		UE_API bool IsPartSelected(const UTransformGizmo& InGizmo, const ETransformGizmoPartIdentifier InPartId) const;

		UE_API FTransform GetGizmoTransform(const UTransformGizmo& InGizmo) const;
		UE_API UGizmoElementHitMultiTarget* GetHitTarget(const UTransformGizmo& InGizmo) const;
		UE_API EGizmoTransformMode GetCurrentMode(const UTransformGizmo& InGizmo) const;

		UE_API FVector2D GetScreenProjectedDirection(const UTransformGizmo& InGizmo, const FVector& InLocalAxis) const;
	};
}

#undef UE_API
