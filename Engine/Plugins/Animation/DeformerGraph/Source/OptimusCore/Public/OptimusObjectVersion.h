// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/Guid.h"

#define UE_API OPTIMUSCORE_API

struct FOptimusObjectVersion
{
	// Not instantiable.
	FOptimusObjectVersion() = delete;

	enum Type
	{
		InitialVersion,

		SwitchToMeshDeformerBase,
		ReparentResourcesAndVariables,
		SwitchToParameterBindingArrayStruct,
		AddBindingsToGraph,
		ComponentProviderSupport,
		SetPrimaryBindingName,
		DataDomainExpansion,
		KernelDataInterface,
		KernelParameterBindingToggleAtomic,
		PropertyBagValueContainer,
		SkinnedMeshWriteDIColorBufferManualFetchSwizzle,
		PropertyPinSupport,
		KernelThreadIndexUsingTotalThreadCount,
		FunctionGraphUseGuid,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	UE_API const static FGuid GUID;
};

#undef UE_API
