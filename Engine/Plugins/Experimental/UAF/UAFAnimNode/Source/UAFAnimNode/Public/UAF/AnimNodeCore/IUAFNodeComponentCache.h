// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FUAFAssetInstanceComponent;

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;

	template<typename... Ts>
	struct IUAFNodeComponentCaches;

	namespace Private
	{
		// Gets desired component from update context
		UAFANIMNODE_API FUAFAssetInstanceComponent* ResolveNodeComponent(FUAFAnimGraphUpdateContext& Context, UScriptStruct* ComponentStruct);
	}

	// A single cached module-component pointer, to avoid needing to re-walk to the root instance / iterate available components per update. 
	template<typename ComponentType>
	struct IUAFNodeComponentCache
	{
		// Called generically from FUAFAnimNode::InitializeAs during node construction.
		void InitializeComponentCache(FUAFAnimGraphUpdateContext& Context)
		{
			CachedComponent = static_cast<ComponentType*>(Private::ResolveNodeComponent(Context, ComponentType::StaticStruct()));
		}

		// Get the desired component
		[[nodiscard]] ComponentType* GetCachedComponent() const
		{
			return CachedComponent;
		}

	private:
		/** Storage for found component */
		ComponentType* CachedComponent = nullptr;
	};

	// IUAFNodeComponentCache bundle variant so one can cache multiple components and we still init them all correctly in FUAFAnimNode::InitializeAs.
	template<typename... Ts>
	struct IUAFNodeComponentCaches : public IUAFNodeComponentCache<Ts>...
	{
		// Called generically from FUAFAnimNode::InitializeAs during node construction.
		void InitializeComponentCache(FUAFAnimGraphUpdateContext& Context)
		{
			(IUAFNodeComponentCache<Ts>::InitializeComponentCache(Context), ...);
		}

		// Get the desired component
		template<typename ComponentType>
		[[nodiscard]] ComponentType* GetCachedComponent() const
		{
			return IUAFNodeComponentCache<ComponentType>::GetCachedComponent();
		}
	};
}
