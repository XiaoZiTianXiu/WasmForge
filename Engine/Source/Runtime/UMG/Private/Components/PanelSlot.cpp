// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PanelSlot)

/////////////////////////////////////////////////////
// UPanelSlot

UPanelSlot::UPanelSlot(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UWidget* UPanelSlot::GetContent() const
{
	return Content;
}

#if WITH_EDITOR
bool UPanelSlot::IsDesignTime() const
{
	return Parent->IsDesignTime();
}
#endif

void UPanelSlot::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);

	// ReleaseSlateResources for Content unless the content is a UUserWidget as they are responsible for releasing their own content.
	if (IsValid(Content) && !Content->IsA<UUserWidget>())
	{
		Content->ReleaseSlateResources(bReleaseChildren);
	}
}

