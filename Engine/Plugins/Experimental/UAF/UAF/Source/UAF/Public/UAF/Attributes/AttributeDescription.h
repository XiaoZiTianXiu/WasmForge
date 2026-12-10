// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF
{
	// An attribute description
	struct FAttributeDescription
	{
		// Our attribute name
		FName Name;

		// The attribute name of our parent (or None if we are at the root)
		FName ParentName;

		// The attribute type
		const UScriptStruct* Type = nullptr;

		// The LOD at which this attribute is active
		int32 LOD = 0;

		FAttributeDescription() = default;

		FAttributeDescription(FName InName, FName InParentName, const UScriptStruct* InType, int32 InLOD)
			: Name(InName)
			, ParentName(InParentName)
			, Type(InType)
			, LOD(InLOD)
		{
		}
	};
}
