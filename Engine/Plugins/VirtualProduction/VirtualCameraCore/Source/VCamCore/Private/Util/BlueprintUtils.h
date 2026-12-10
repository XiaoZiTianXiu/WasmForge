// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UVCamComponent;
class UVCamOutputProviderBase;

namespace UE::VCamCore
{
	/** @return Whether the given VCamComponent is allowed to be initialized (e.g. cannot be if is in a Blueprint world) */
	bool CanInitVCamInstance(UVCamComponent* Component);
	/** @return Whether the given VCamComponent is allowed to be initialized (e.g. cannot be if is in a Blueprint world) */
	bool CanInitVCamOutputProvider(UVCamOutputProviderBase* OutputProvider);
}
