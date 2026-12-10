// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/PCGCopyAttributes.h"

#include "PCGAttributeTransferElement.generated.h"

UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UE_DEPRECATED(5.5, "Use UPCGCopyAttributeSettings") UPCGAttributeTransferSettings : public UPCGCopyAttributesSettings
{
	GENERATED_BODY()

public:
	UPCGAttributeTransferSettings()
		: UPCGCopyAttributesSettings()
	{
#if WITH_EDITOR
		bExposeToLibrary = false;
#endif // WITH_EDITOR

		// Reset default values to the ones of Attribute Transfer, not inherited from CopyAttributes
		InputSource = FPCGAttributePropertyInputSelector();
		OutputTarget = FPCGAttributePropertyOutputSelector();
	}
};
