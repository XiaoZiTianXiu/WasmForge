// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialValuesDynamic/DMMaterialValueRenderTargetDynamic.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMaterialValueRenderTargetDynamic)

UDMMaterialValueRenderTargetDynamic::UDMMaterialValueRenderTargetDynamic()
{
}

#if WITH_EDITOR
TSharedPtr<FJsonValue> UDMMaterialValueRenderTargetDynamic::JsonSerialize() const
{
	return nullptr;
}

bool UDMMaterialValueRenderTargetDynamic::JsonDeserialize(const TSharedPtr<FJsonValue>& InJsonValue)
{
	return false;
}

bool UDMMaterialValueRenderTargetDynamic::IsDefaultValue() const
{
	return true;
}

void UDMMaterialValueRenderTargetDynamic::ApplyDefaultValue()
{
}

void UDMMaterialValueRenderTargetDynamic::CopyDynamicPropertiesTo(UDMMaterialComponent* InDestinationComponent) const
{	
}
#endif

void UDMMaterialValueRenderTargetDynamic::CopyParametersFrom_Implementation(UObject* InOther)
{
	// Overridden to do nothing
	// The render target texture should not be copied as it's unique per instance.
}

void UDMMaterialValueRenderTargetDynamic::SetMIDParameter(UMaterialInstanceDynamic* InMID) const
{
}
