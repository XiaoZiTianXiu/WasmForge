// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA

#include "Rigs/RigHierarchyDefines.h"

class USkeleton;
struct FControlRigAssetStrongReference;
struct FInstancedPropertyBag;

namespace UE::UAF::ControlRig
{
	/**
	 * FDescRefreshTarget
	 *
	 * The descriptor state that a rebuild reads and writes.
	 *
	 * Both Control Rig descriptors declare this state themselves, because they derive from different anim
	 * node bases and a USTRUCT has one base. Passing it through keeps the rebuild in one place.
	 */
	struct FDescRefreshTarget
	{
		const FControlRigAssetStrongReference& ControlRigReference;
		USkeleton* PreviewSkeleton;
		TArray<FName>& ExposedPropertyVariableNames;
		TArray<FName>& ExposedPropertyControlNames;
		TArray<ERigControlType>& ExposedPropertyControlTypes;
		FInstancedPropertyBag& InputBindings;
		FInstancedPropertyBag& InputDefaults;
	};

	/**
	 * Rebuilds a descriptor's exposed bindings and their default values from its rig.
	 *
	 * The caller must have confirmed Utils::CanRefresh first: this reads the rig, so it needs the rig
	 * loaded and it runs on the game thread.
	 */
	void RefreshDescBindings(const FDescRefreshTarget& Target);
}

#endif // WITH_EDITORONLY_DATA
