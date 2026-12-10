// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DeltaVisualizations/PCGDeltaBaseVisualization.h"

#include "DeltaVisualizations/PCGDeltaVisualizationHelpers.h"

TArray<FPCGDeltaVisualizerColumnInfo> FPCGDeltaBaseVisualization::GetColumnInfos() const
{
	TArray<FPCGDeltaVisualizerColumnInfo> Columns;
	PCGDeltaVisualization::Helpers::AppendBaseDeltaColumns(Columns);
	return Columns;
}

FText FPCGDeltaBaseVisualization::GetCellText(const FName ColumnId, const FPCGDeltaKey& DeltaKey, const FConstStructView Delta) const
{
	return PCGDeltaVisualization::Helpers::GetBaseDeltaCellText(ColumnId, DeltaKey, Delta);
}
