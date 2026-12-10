// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataVisualizations/PCGParamDataVisualization.h"

#include "PCGData.h"
#include "DataVisualizations/PCGDataVisualizationHelpers.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"

#define LOCTEXT_NAMESPACE "PCGParamDataVisualization"

FPCGTableVisualizerInfo IPCGParamDataVisualization::GetTableVisualizerInfoWithDomain(const UPCGData* Data, const FPCGMetadataDomainID& DomainID) const
{
	return PCGDataVisualizationHelpers::CreateDefaultMetadataColumnInfos(Data, DomainID);
}

#undef LOCTEXT_NAMESPACE
