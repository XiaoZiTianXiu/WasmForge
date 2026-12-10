// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphUtilities.h"
#include "EdGraphSchema_K2.h"

#include "SLiveLinkSubjectNameGraphPin.h"
#include "SLiveLinkSubjectRepresentationGraphPin.h"


class FLiveLinkGraphPanelPinFactory : public FGraphPanelPinFactory
{
	virtual TSharedPtr<class SGraphPin> CreatePin(class UEdGraphPin* InPin) const override
	{
		if (InPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
		{
			if (UScriptStruct* PinStructType = Cast<UScriptStruct>(InPin->PinType.PinSubCategoryObject.Get()))
			{
				if (PinStructType == FLiveLinkSubjectRepresentation::StaticStruct())
				{
					return SNew(SLiveLinkSubjectRepresentationGraphPin, InPin);
				}
				else if (PinStructType == FLiveLinkSubjectName::StaticStruct())
				{
					return SNew(SLiveLinkSubjectNameGraphPin, InPin);
				}
			}
		}

		return nullptr;
	}
};
