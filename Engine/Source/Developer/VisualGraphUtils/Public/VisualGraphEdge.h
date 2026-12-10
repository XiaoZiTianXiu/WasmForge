// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"
#include "VisualGraphElement.h"

#include "VisualGraphEdge.generated.h"

#define UE_API VISUALGRAPHUTILS_API

class FVisualGraph;

UENUM()
enum class EVisualGraphEdgeDirection : uint8
{
	SourceToTarget,
	TargetToSource,
	BothWays
};

class FVisualGraphEdge : public FVisualGraphElement
{
public:

	FVisualGraphEdge()
	: FVisualGraphElement()
	, Direction(EVisualGraphEdgeDirection::SourceToTarget)
	{}

	virtual ~FVisualGraphEdge() override = default;

	int32 GetSourceNode() const { return SourceNode; }
	int32 GetTargetNode() const { return TargetNode; }
	EVisualGraphEdgeDirection GetDirection() const { return Direction; }

protected:

	UE_API virtual FString DumpDot(const FVisualGraph* InGraph, int32 InIndendation) const override;

	int32 SourceNode;
	int32 TargetNode;
	EVisualGraphEdgeDirection Direction;

	friend class FVisualGraph;
	friend class FVisualGraphSubGraph;
};

#undef UE_API
