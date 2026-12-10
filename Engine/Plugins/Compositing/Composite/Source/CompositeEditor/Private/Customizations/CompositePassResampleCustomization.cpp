// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePassResampleCustomization.h"
#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/UnrealType.h"
#include "UObject/NameTypes.h"

#include "CompositeRenderTargetResolutionCustomization.h"
#include "DetailLayoutBuilder.h"
#include "Passes/CompositePassResample.h"

TSharedRef<IDetailCustomization> FCompositePassResampleCustomization::MakeInstance()
{
	return MakeShared<FCompositePassResampleCustomization>();
}

void FCompositePassResampleCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	FCompositePassBaseCustomization::CustomizeDetails(DetailLayout);

	// The pass has no render target, so its resolution property is named TargetResolution rather than
	// the RenderTargetResolution the identifier defaults to. Same picker, different property name.
	DetailLayout.RegisterInstancedCustomPropertyTypeLayout(NAME_IntPoint, FOnGetPropertyTypeCustomizationInstance::CreateLambda([]
		{
			return MakeShared<FResolutionTypeCustomization>();
		}),
		MakeShared<FResolutionPropertyIdentifier>(GET_MEMBER_NAME_CHECKED(UCompositePassResample, TargetResolution)));
}

