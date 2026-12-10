// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Rigs/RigHierarchyDefines.h"
#include "RigHierarchyKeyLibrary.generated.h"

#define UE_API CONTROLRIG_API

/**
 * FRigHierarchyKey holds the element or component key it wraps in unreflected members, so
 * scripts and blueprints see a struct without any properties on it. These helpers are the only
 * way for them to read a hierarchy key, or to build one for the hierarchy APIs that take one.
 */
UCLASS(MinimalAPI)
class URigHierarchyKeyLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/** True if InKey addresses an element rather than a component. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(ScriptMethod="IsElement", DisplayName="Is Element (Rig Hierarchy Key)"))
	static UE_API bool IsHierarchyKeyElement(const FRigHierarchyKey& InKey);

	/** True if InKey addresses a component rather than an element. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(ScriptMethod="IsComponent", DisplayName="Is Component (Rig Hierarchy Key)"))
	static UE_API bool IsHierarchyKeyComponent(const FRigHierarchyKey& InKey);

	/** The element InKey addresses, or the element owning the component it addresses. Invalid if InKey is unset. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(ScriptMethod="GetElement", DisplayName="Get Element Key (Rig Hierarchy Key)"))
	static UE_API FRigElementKey GetElementKeyFromHierarchyKey(const FRigHierarchyKey& InKey);

	/** The component InKey addresses. Invalid unless InKey addresses a component. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(ScriptMethod="GetComponent", DisplayName="Get Component Key (Rig Hierarchy Key)"))
	static UE_API FRigComponentKey GetComponentKeyFromHierarchyKey(const FRigHierarchyKey& InKey);

	/** Wraps InElementKey so it can be handed to the hierarchy APIs that take a hierarchy key. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Make Hierarchy Key (Rig Element Key)"))
	static UE_API FRigHierarchyKey MakeHierarchyKeyFromElementKey(const FRigElementKey& InElementKey);

	/** Wraps InComponentKey so it can be handed to the hierarchy APIs that take a hierarchy key. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Make Hierarchy Key (Rig Component Key)"))
	static UE_API FRigHierarchyKey MakeHierarchyKeyFromComponentKey(const FRigComponentKey& InComponentKey);
};

#undef UE_API
