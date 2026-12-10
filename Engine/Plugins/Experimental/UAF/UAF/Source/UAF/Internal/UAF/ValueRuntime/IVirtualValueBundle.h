// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#define UE_API UAF_API

struct FAnimNextGraphLODPose;

namespace UE::UAF
{
class FPoseValueBundleSnapshot;
struct FTraitPtr;
struct FWeakAnimGraphReference;
}

namespace UE::UAF
{

// Implementation of a value bundle 'virtual value' that can represent a number of underlying concepts, e.g.:
// - A concrete value bundle
// - A legacy LOD pose
// - The result of reading a referenced system's output
// - An inline or owned graph instance
class IVirtualValueBundle
{
public:
	virtual ~IVirtualValueBundle() = default;

	// Get the LOD pose this bundle represents
	virtual const FAnimNextGraphLODPose* GetLODPose() const { return nullptr; }

	// Get a value bundle snapshot. Resolve it through GetPose(CurrentSchema) during evaluation.
	virtual const FPoseValueBundleSnapshot* GetValueBundleSnapshot() const { return nullptr; }

	// Get an anim graph reference that represents a 'virtual' value bundle - i.e. the result of evaluating the graph in-line
	virtual const FWeakAnimGraphReference* GetAnimGraphReference() const { return nullptr; }
	
	// Get an inline child ptr that represents a 'virtual' value bundle - i.e. the result of evaluating the graph fragment in-line
	virtual const FTraitPtr* GetInlineGraph() const { return nullptr; }
};

}

#undef UE_API
