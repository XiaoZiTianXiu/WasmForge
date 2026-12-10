// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"

namespace UE::UAF::Layering
{
	struct IUAFLayerNode
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFLayerNode"));

		virtual ~IUAFLayerNode() = default;
		virtual void ResetBlendState() = 0;

		// Whether the layer is fully blended out and not suspended by its content, see IUAFNodeContentState
		virtual bool CanBePruned() const = 0;

		// Whether the layer is disabled or suspended and fully blended out. See CanBePruned for the difference.
		virtual bool IsFullyBlendedOut() const = 0;
	};
}
