// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/PlatformCrt.h"
#include "Misc/Optional.h"
#include "VisualGraphElement.h"

#define UE_API VISUALGRAPHUTILS_API

class FVisualGraph;

class FVisualGraphNode : public FVisualGraphElement
{
public:

	FVisualGraphNode()
	: FVisualGraphElement()
	, Shape()
	, SubGraphIndex(INDEX_NONE)
	{}

	virtual ~FVisualGraphNode() override = default;

	TOptional<EVisualGraphShape> GetShape() const { return Shape; }
	void SetShape(EVisualGraphShape InValue) { Shape = InValue; }

protected:

	UE_API virtual FString DumpDot(const FVisualGraph* InGraph, int32 InIndendation) const override;

	TOptional<EVisualGraphShape> Shape;
	int32 SubGraphIndex;

	friend class FVisualGraph;
	friend class FVisualGraphSubGraph;
};

#undef UE_API
