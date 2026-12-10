// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Math/IntPoint.h"

class UMaterial;
class UMaterialExpression;

/**
 * Algorithm for arranging material nodes.
 */
class FDMMaterialNodeArranger
{
public:
	FDMMaterialNodeArranger(UMaterial* InDynamicMaterial);

	void ArrangeNodes();

protected:
	static int32 GetNodeWidth(UMaterialExpression& InNode);

	UMaterial* DynamicMaterial;
	TMap<UMaterialExpression*, FIntPoint> NodePositions;
	FIntPoint OffsetStart = {0, 0};

	void ArrangeMaterialInputNodes(UMaterialExpression* MaterialInputExpression);

	void ArrangeNode(TMap<UMaterialExpression*, FIntPoint>& InOutNodePositions, const FIntPoint& InOffsetStart,
		UMaterialExpression* InNode, FIntPoint& InOutNodeSize);
};
