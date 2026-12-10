// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencerSection.h"

class FSequencerSectionPainter;

class FSubtitleSequencerSection
	: public FSequencerSection
	, public TSharedFromThis<FSubtitleSequencerSection>
{
public:
	FSubtitleSequencerSection(UMovieSceneSection& InSection)
		: FSequencerSection(InSection)
	{}

	// ISequencerSection interface
	virtual FText GetSectionTitle() const override;
	virtual int32 OnPaintSection(FSequencerSectionPainter& Painter) const override;
};
