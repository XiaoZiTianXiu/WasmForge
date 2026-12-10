// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAudioSection.h"

FMetaHumanAudioSection::FMetaHumanAudioSection(UMovieSceneSection& InSection, TWeakPtr<ISequencer> InSequencer)
	: FAudioSection{ InSection, InSequencer }
{
}

bool FMetaHumanAudioSection::SectionIsResizable() const
{
	return false;
}

bool FMetaHumanAudioSection::IsReadOnly() const
{
	return true;
}
