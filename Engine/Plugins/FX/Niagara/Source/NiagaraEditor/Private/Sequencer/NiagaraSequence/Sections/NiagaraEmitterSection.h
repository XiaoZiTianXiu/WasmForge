// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencerSection.h"

class UMovieSceneNiagaraEmitterSection;

/**
*	Visual representation of UMovieSceneNiagaraEmitterTimedSection
*/
class FNiagaraEmitterSection : public ISequencerSection
{
public:
	FNiagaraEmitterSection(UMovieSceneNiagaraEmitterSection &InEmitterSection);

	//~ ISequencerSection interface
	virtual UMovieSceneSection* GetSectionObject(void) override;
	virtual int32 OnPaintSection(FSequencerSectionPainter& InPainter) const override;
	virtual FText GetSectionTitle(void) const override;
	virtual float GetSectionHeight(const UE::Sequencer::FViewDensityInfo& ViewDensity) const override;

private:
	TWeakObjectPtr<UMovieSceneNiagaraEmitterSection> EmitterSection;
};