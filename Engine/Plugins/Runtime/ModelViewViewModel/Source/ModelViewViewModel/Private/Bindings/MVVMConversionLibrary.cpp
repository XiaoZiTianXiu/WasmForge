// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Bindings/MVVMConversionLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MVVMConversionLibrary)

ESlateVisibility UMVVMConversionLibrary::Conv_BoolToSlateVisibility(bool bIsVisible, ESlateVisibility TrueCaseVisibility, ESlateVisibility FalseCaseVisibility)
{
	return bIsVisible ? TrueCaseVisibility : FalseCaseVisibility;
}
