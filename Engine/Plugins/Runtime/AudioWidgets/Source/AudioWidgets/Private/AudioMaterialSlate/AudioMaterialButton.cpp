// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AudioMaterialSlate/AudioMaterialButton.h"
#include "AudioMaterialSlate/AudioMaterialSlateTypes.h"
#include "AudioMaterialSlate/SAudioMaterialButton.h"
#include "AudioWidgetsStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioMaterialButton)

#define LOCTEXT_NAMESPACE "AudioWidgets"

UAudioMaterialButton::UAudioMaterialButton()
{
	//get default style
	WidgetStyle = FAudioWidgetsStyle::Get().GetWidgetStyle<FAudioMaterialButtonStyle>("AudioMaterialButton.Style");
}

#if WITH_EDITOR
const FText UAudioMaterialButton::GetPaletteCategory()
{
	return LOCTEXT("PaletteCategory", "AudioMaterial");
}
#endif // WITH_EDITOR

void UAudioMaterialButton::SynchronizeProperties()
{
	Super::SynchronizeProperties();

	if (!Button.IsValid())
	{
		return;
	}

	Button->SetPressedState(bIsPressed);
	Button->ApplyNewMaterial();
}

void UAudioMaterialButton::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Button.Reset();
}

bool UAudioMaterialButton::GetIsPressed() const
{
	return bIsPressed;
}

void UAudioMaterialButton::SetIsPressed(bool InPressed)
{
	if (!Button.IsValid())
	{
		return;
	}

	if (bIsPressed != InPressed)
	{
		bIsPressed = InPressed;
		OnButtonPressedChangedEvent.Broadcast(InPressed);
	}
}

TSharedRef<SWidget> UAudioMaterialButton::RebuildWidget()
{
	Button = SNew(SAudioMaterialButton)
		.Owner(this)
		.AudioMaterialButtonStyle(&WidgetStyle)
		.bIsPressedAttribute(bIsPressed)
		.OnBooleanValueChanged(BIND_UOBJECT_DELEGATE(FOnBooleanValueChanged, HandleOnPressedValueChanged))
		.OnMouseCaptureBegin(BIND_UOBJECT_DELEGATE(FSimpleDelegate, HandleOnMouseCaptureBegin))
		.OnMouseCaptureEnd(BIND_UOBJECT_DELEGATE(FSimpleDelegate, HandleOnMouseCaptureEnd));

	return Button.ToSharedRef();
}

void UAudioMaterialButton::HandleOnPressedValueChanged(bool InPressedSate)
{
	bIsPressed = InPressedSate;
	OnButtonPressedChangedEvent.Broadcast(InPressedSate);
}

void UAudioMaterialButton::HandleOnMouseCaptureBegin()
{
	OnMouseCaptureBegin.Broadcast();
}

void UAudioMaterialButton::HandleOnMouseCaptureEnd()
{
	OnMouseCaptureEnd.Broadcast();
}

#undef LOCTEXT_NAMESPACE
