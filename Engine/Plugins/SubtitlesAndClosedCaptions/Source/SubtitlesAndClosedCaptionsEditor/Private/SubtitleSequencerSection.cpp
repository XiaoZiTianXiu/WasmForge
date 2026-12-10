// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubtitleSequencerSection.h"

#include "MovieSceneSection.h"
#include "MovieSceneSubtitleSection.h"
#include "SequencerSectionPainter.h"
#include "Subtitles/SubtitlesAndClosedCaptionsDelegates.h"

FText FSubtitleSequencerSection::GetSectionTitle() const
{
	if (TStrongObjectPtr<const UMovieSceneSection> SectionPin = WeakSection.Pin())
	{
		const UMovieSceneSubtitleSection& SubtitlesSection = *CastChecked<const UMovieSceneSubtitleSection>(SectionPin.Get());
		if (const USubtitleAsset* SubtitleAsset = SubtitlesSection.GetSubtitle())
		{
			const TArray<FSubtitleAssetData>& Subtitles = SubtitleAsset->Subtitles;
			if (!Subtitles.IsEmpty())
			{
				return Subtitles[0].Text;
			}
			else
			{
				return NSLOCTEXT("FSubtitlesSequencerSection", "EmptySubtitleAsset", "Empty Subtitle");
			}
		}
	}

	return NSLOCTEXT("FSubtitlesSequencerSection", "NoSubtitleName", "No Subtitle");
}

int32 FSubtitleSequencerSection::OnPaintSection(FSequencerSectionPainter& Painter) const
{
	int32 LayerId = Painter.PaintSectionBackground();
	return LayerId;
}
