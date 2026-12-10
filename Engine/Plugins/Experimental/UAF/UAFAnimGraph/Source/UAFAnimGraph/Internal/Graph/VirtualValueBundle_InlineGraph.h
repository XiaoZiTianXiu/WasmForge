// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/WeakAnimGraphReference.h"
#include "TraitCore/TraitPtr.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"

#define UE_API UAFANIMGRAPH_API

namespace UE::UAF
{

struct FVirtualValueBundle_InlineGraph : public IVirtualValueBundle
{
	explicit FVirtualValueBundle_InlineGraph(const FTraitPtr& InTraitPtr)
		: TraitPtr(InTraitPtr)
	{}

private:
	// IVirtualValueBundle interface
	UE_API virtual const FTraitPtr* GetInlineGraph() const override;

	FTraitPtr TraitPtr;
};

}

#undef UE_API