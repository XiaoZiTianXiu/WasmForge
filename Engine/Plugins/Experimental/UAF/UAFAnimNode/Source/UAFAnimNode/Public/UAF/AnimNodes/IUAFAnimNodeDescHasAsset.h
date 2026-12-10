// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescInterfaceId.h"

namespace UE::UAF
{
	struct IUAFAnimNodeDescHasAsset
	{
		static constexpr FUAFAnimNodeDescInterfaceId InterfaceId = FUAFAnimNodeDescInterfaceId::MakeFromString(TEXT("IUAFAnimNodeDescHasAsset"));

		virtual ~IUAFAnimNodeDescHasAsset() = default;
		[[nodiscard]] virtual UObject* GetAsset() const = 0;
		[[nodiscard]] virtual FName GetAssetPropertyName() const = 0;

		// Whether editors should show the asset selector widget for this desc in its current state
		[[nodiscard]] virtual bool ShowAssetWidget() const { return true; }
	};
}
