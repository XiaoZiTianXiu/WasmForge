// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeViewProjectionComponentCustomization.h"

#include "CompositeCustomizationHelpers.h"
#include "Components/CompositeViewProjectionComponent.h"
#include "DetailLayoutBuilder.h"

#define LOCTEXT_NAMESPACE "FCompositeViewProjectionComponentCustomization"

TSharedRef<IDetailCustomization> FCompositeViewProjectionComponentCustomization::MakeInstance()
{
	return MakeShared<FCompositeViewProjectionComponentCustomization>();
}

void FCompositeViewProjectionComponentCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	TSharedPtr<IPropertyHandle> CameraActorHandle = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UCompositeViewProjectionComponent, CameraActor));
	CompositeCustomizationHelpers::CustomizeCameraActorProperty(DetailLayout, CameraActorHandle);
}

#undef LOCTEXT_NAMESPACE
