// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DeltaVisualizations/PCGDeltaVisualization.h"

/** Default visualizer registered to FPCGDeltaBase. Shows common delta metadata columns. */
class FPCGDeltaBaseVisualization : public IPCGDeltaVisualization
{
public:
	virtual TArray<FPCGDeltaVisualizerColumnInfo> GetColumnInfos() const override;
	virtual FText GetCellText(FName ColumnId, const FPCGDeltaKey& DeltaKey, FConstStructView Delta) const override;
};
