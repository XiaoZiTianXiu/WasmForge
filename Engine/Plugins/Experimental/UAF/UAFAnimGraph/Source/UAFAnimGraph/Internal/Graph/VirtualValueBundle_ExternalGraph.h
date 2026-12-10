// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/WeakAnimGraphReference.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"

#define UE_API UAFANIMGRAPH_API

namespace UE::UAF
{

struct FVirtualValueBundle_ExternalGraph : public IVirtualValueBundle
{
	explicit FVirtualValueBundle_ExternalGraph(const FWeakAnimGraphReference& InGraphReference)
		: WeakGraphReference(InGraphReference)
	{}

	explicit FVirtualValueBundle_ExternalGraph(const FAnimGraphReference& InGraphReference)
		: WeakGraphReference(InGraphReference)
	{}

private:
	// IVirtualValueBundle interface
	UE_API virtual const FWeakAnimGraphReference* GetAnimGraphReference() const override;

	FWeakAnimGraphReference WeakGraphReference;
};

}

#undef UE_API