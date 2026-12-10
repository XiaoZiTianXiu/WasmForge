// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CustomizableSequencerTracksStyle.h"
#include "SequencerTrackBP.h"

#include "Styling/SlateStyleRegistry.h"

FName FCustomizableSequencerTracksStyle::StyleName("CustomizableSequencerTracksStyle");

FCustomizableSequencerTracksStyle::FCustomizableSequencerTracksStyle()
	: FSlateStyleSet(StyleName)
{
	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FCustomizableSequencerTracksStyle::~FCustomizableSequencerTracksStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}

FCustomizableSequencerTracksStyle& FCustomizableSequencerTracksStyle::Get()
{
	static FCustomizableSequencerTracksStyle Inst;
	return Inst;
}

void FCustomizableSequencerTracksStyle::RegisterNewTrackType(TSubclassOf<USequencerTrackBP> TrackType)
{
	UClass* Class = TrackType.Get();
	if (Class)
	{
		USequencerTrackBP* CDO = Cast<USequencerTrackBP>(Class->GetDefaultObject());
		Set(Class->GetFName(), new FSlateBrush(CDO->Icon));
	}
}
