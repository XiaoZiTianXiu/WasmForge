// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/LevelSequence/NiagaraSystemSpawnSection.h"
#include "MovieScene/MovieSceneNiagaraSystemSpawnSection.h"
#include "SequencerSectionPainter.h"

FNiagaraSystemSpawnSection::FNiagaraSystemSpawnSection(UMovieSceneSection& InSection)
	: Section(Cast<UMovieSceneNiagaraSystemSpawnSection>(&InSection))
{
}

UMovieSceneSection* FNiagaraSystemSpawnSection::FNiagaraSystemSpawnSection::GetSectionObject()
{
	return Section.Get();
}

int32 FNiagaraSystemSpawnSection::OnPaintSection(FSequencerSectionPainter& InPainter) const
{
	return InPainter.PaintSectionBackground(FLinearColor::Red);
}

FText FNiagaraSystemSpawnSection::GetSectionTitle() const
{
	return NSLOCTEXT("NiagaraSystemSpawnSection", "LifeCycleLabel", "Life Cycle");
}