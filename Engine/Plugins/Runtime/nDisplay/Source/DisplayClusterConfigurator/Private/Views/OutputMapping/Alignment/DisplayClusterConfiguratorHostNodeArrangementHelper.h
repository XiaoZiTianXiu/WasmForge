// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Views/OutputMapping/IDisplayClusterConfiguratorViewOutputMapping.h"

class UDisplayClusterConfiguratorHostNode;

class FDisplayClusterConfiguratorHostNodeArrangementHelper
{
public:
	FDisplayClusterConfiguratorHostNodeArrangementHelper(const FHostNodeArrangementSettings& InArrangementSettings) :
		ArrangementSettings(InArrangementSettings)
	{ }

	void PlaceNodes(const TArray<UDisplayClusterConfiguratorHostNode*>& HostNodes);

private:
	UDisplayClusterConfiguratorHostNode* CheckForOverlap(UDisplayClusterConfiguratorHostNode* HostNode, FVector2D DesiredPosition);

private:
	FHostNodeArrangementSettings ArrangementSettings;

	TArray<UDisplayClusterConfiguratorHostNode*> ManuallyPlacedNodes;
	TArray<UDisplayClusterConfiguratorHostNode*> AutomaticallyPlacedNodes;
};