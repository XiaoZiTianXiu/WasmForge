// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"
#include "UAF/AnimOpCore/UAFCachedPoseKey.h"
#include "UObject/NameTypes.h"

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	class FUAFLayerStackNode;
	struct FUAFLayerConfig;
	
	struct FUAFLayerStackScope
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FUAFLayerStackScope"));

		// Returns the key the input pose of the specified layer is cached under, 0 being the base layer.
		// The base layer input is the pose handed to the layer stack, every other layer's input is the previous layer output.
		// Each layer stack instance has its own keys. Ensures and returns an invalid key when the layer index is out of range.
		[[nodiscard]] UE_API FUAFCachedPoseKey MakeLayerInputCachedPoseKey(int32 LayerIndex) const;

	private:
		friend class FUAFLayerStackNode;

		// Replaces the layer names with the ones of LayerConfig. Without a base layer the stack has no layers, so no names are kept.
		void BuildLayerNames(const FUAFLayerConfig& LayerConfig);

		// Name of every layer, the base layer first.
		TArray<FName> LayerNames;
	};
}

#undef UE_API
