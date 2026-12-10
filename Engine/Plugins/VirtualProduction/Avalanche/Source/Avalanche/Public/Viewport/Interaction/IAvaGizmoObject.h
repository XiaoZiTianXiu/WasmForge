// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IAvaGizmoObject.generated.h"

class UAvaGizmoComponent;
class UObject;

/**
 * Interface for objects that can be (optionally) represented as gizmos.
 * Toggling only occurs in-editor, but objects can be gizmos at runtime (ie. used for booleans only)
 */
UINTERFACE(Blueprintable)
class AVALANCHE_API UAvaGizmoObjectInterface : public UInterface
{
	GENERATED_BODY()
};

class AVALANCHE_API IAvaGizmoObjectInterface
{
	GENERATED_BODY()
	
public:
	/** Whether to show the callee as a gizmo or not */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Editor")
	void ToggleGizmo(const UAvaGizmoComponent* InGizmoComponent, const bool bShowAsGizmo = true);
};
