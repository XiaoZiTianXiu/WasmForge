// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/DescriptorWrapper.h"
#include "MuR/Parameters.h"
#include "UObject/StrongObjectPtr.h"


/** Parameter values of a Mutable update, read directly from an instance descriptor instead of being copied.
 *
 * Values not set in the descriptor use the default value of the model. */
class FCustomizableObjectParameters : public UE::Mutable::Private::FParameters
{
public:
	/** Must be created in the game thread. Keeps a copy of the descriptor and logs the values that the model does not accept. */
	CUSTOMIZABLEOBJECT_API FCustomizableObjectParameters(const FCustomizableObjectInstanceDescriptor& InDescriptor, const TSharedPtr<const UE::Mutable::Private::FModel>& InModel);

	/** Must be created in the game thread. Shares the descriptor instead of copying it, so it must not be modified from now on. */
	CUSTOMIZABLEOBJECT_API FCustomizableObjectParameters(const TStrongObjectPtr<UDescriptorWrapper>& InDescriptor, const TSharedPtr<const UE::Mutable::Private::FModel>& InModel);

	// FParameters interface
	CUSTOMIZABLEOBJECT_API virtual bool GetBoolValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual int32 GetIntValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual float GetFloatValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual void GetColorValue(int32 Index, FVector4f& OutColor) const override;
	CUSTOMIZABLEOBJECT_API virtual UE::Mutable::Private::FProjector GetProjectorValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual TSoftObjectPtr<UObject> GetSoftObjectValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual void GetStringValue(int32 Index, FString& OutValue) const override;
	CUSTOMIZABLEOBJECT_API virtual void GetMatrixValue(int32 Index, FMatrix44f& OutValue) const override;
	CUSTOMIZABLEOBJECT_API virtual UE::Mutable::Private::TManagedPtr<const FInstancedStruct> GetInstancedStructValue(int32 Index) const override;
	CUSTOMIZABLEOBJECT_API virtual void GetPrimitiveValue(int32 Index, UE::Mutable::Private::FPrimitiveExpr& OutValue) const override;

private:
	/** A UObject so that the UObjects referenced by the descriptor stay reachable for as long as the values can be read. */
	TStrongObjectPtr<UDescriptorWrapper> Descriptor;

	/** Values of the InstancedStruct parameters set in the descriptor, by model parameter index. Read from any thread. */
	TMap<int32, UE::Mutable::Private::TManagedPtr<const FInstancedStruct>> InstancedStructValues;
};
