// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PCGPin.h"

class IPVRenderSettings;
class SCollectionSpreadSheetWidget;
class UPCGNode;
class UPVBaseSettings;

namespace PV::Graph
{
	UPVBaseSettings* GetNodeSettings(const UPCGNode* InNode);
	IPVRenderSettings* GetRenderSettings(const UPCGNode* InNode);
	
	UPCGPin* GetInPinFromNode(UPCGNode* InNode);
	UPCGPin* GetOutPinFromNode(UPCGNode* InNode);
	UPCGPin* GetUpstreamPin(UPCGPin* InPin);
	UPCGPin* GetDownstreamPin(UPCGPin* InPin);

	TArray<TObjectPtr<UPCGPin>> GetAllPVPinsFromNode(const UPCGNode* InNode);

	template <typename PVDataType>
	requires std::is_base_of_v<FPCGDataTypeInfo, PVDataType>
	bool IsPinOfType(UPCGPin* InPin)
	{
		return InPin && InPin->GetCurrentTypesID() == FPCGDataTypeIdentifier{PVDataType::AsId()};
	}
}
