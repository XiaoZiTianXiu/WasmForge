// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHICoreResourceCollection.h"
#include "VulkanResources.h"

#if PLATFORM_SUPPORTS_BINDLESS_RENDERING
using FVulkanResourceCollection = UE::RHICore::FGenericResourceCollection;

template<>
struct TVulkanResourceTraits<FRHIResourceCollection>
{
	using TConcreteType = FVulkanResourceCollection;
};
#endif