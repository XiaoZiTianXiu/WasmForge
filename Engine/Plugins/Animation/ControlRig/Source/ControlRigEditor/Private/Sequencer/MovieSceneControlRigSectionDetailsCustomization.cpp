// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/MovieSceneControlRigSectionDetailsCustomization.h"
#include "DetailLayoutBuilder.h"

TSharedRef<IDetailCustomization> FMovieSceneControlRigSectionDetailsCustomization::MakeInstance()
{
	return MakeShareable(new FMovieSceneControlRigSectionDetailsCustomization);
}

void FMovieSceneControlRigSectionDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	// Hide recording UI
	DetailLayout.HideCategory("Sequence Recording");

	// @TODO: restrict subsequences property to only accept control rig sequences
}