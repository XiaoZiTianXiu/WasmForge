// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AudioMaterialSlate/AudioMaterialEnvelope.h"
#include "AudioMaterialSlate/AudioMaterialSlateTypes.h"
#include "AudioMaterialSlate/SAudioMaterialEnvelope.h"
#include "AudioWidgetsStyle.h"
#include "Widgets/SWeakWidget.h"
#include "Components/AudioComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioMaterialEnvelope)

#define LOCTEXT_NAMESPACE "AudioWidgets"

UAudioMaterialEnvelope::UAudioMaterialEnvelope()
{
	//get default style
	WidgetStyle = FAudioWidgetsStyle::Get().GetWidgetStyle<FAudioMaterialEnvelopeStyle>("AudioMaterialEnvelope.Style");
}

#if WITH_EDITOR
const FText UAudioMaterialEnvelope::GetPaletteCategory()
{
	return LOCTEXT("PaletteCategory", "AudioMaterial");
}
#endif

void UAudioMaterialEnvelope::SynchronizeProperties()
{
	Super::SynchronizeProperties();

	if (!EnvelopeCurve.IsValid())
	{
		return;
	}

	EnvelopeCurve->ApplyNewMaterial();
}

void UAudioMaterialEnvelope::ReleaseSlateResources(bool bReleaseChildren)
{
	EnvelopeCurve.Reset();
}

TSharedRef<SWidget> UAudioMaterialEnvelope::RebuildWidget()
{
	EnvelopeCurve = SNew(SAudioMaterialEnvelope)
		.Owner(this)
		.AudioMaterialEnvelopeStyle(&WidgetStyle)
		.EnvelopeSettings(&EnvelopeSettings);

	return EnvelopeCurve.ToSharedRef();
}

#undef LOCTEXT_NAMESPACE
