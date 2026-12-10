// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerScriptingEditor.h"
#include "ExtensionLibraries/MovieSceneBindingExtensions.h"
#include "ExtensionLibraries/MovieSceneBindingTagExtensions.h"
#include "ExtensionLibraries/MovieSceneConditionExtensions.h"
#include "ExtensionLibraries/MovieSceneEventTrackExtensions.h"
#include "ExtensionLibraries/MovieSceneFolderExtensions.h"
#include "ExtensionLibraries/MovieScenePropertyTrackExtensions.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "ExtensionLibraries/MovieSceneSectionEasingExtensions.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "ExtensionLibraries/MovieSceneTimeWarpExtensions.h"
#include "ExtensionLibraries/MovieSceneTrackExtensions.h"
#include "ExtensionLibraries/MovieSceneVectorTrackExtensions.h"
#include "SequencerTools.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FSequencerScriptingEditorModule"

void FSequencerScriptingEditorModule::StartupModule()
{
	SequencerToolsRegistration.Emplace(USequencerToolsFunctionLibrary::StaticClass());
	ConditionToolsetRegistration.Emplace(UMovieSceneConditionExtensions::StaticClass());
	EventTrackToolsetRegistration.Emplace(UMovieSceneEventTrackExtensions::StaticClass());
	FolderToolsetRegistration.Emplace(UMovieSceneFolderExtensions::StaticClass());
	TrackToolsetRegistration.Emplace(UMovieSceneTrackExtensions::StaticClass());
	PropertyTrackToolsetRegistration.Emplace(UMovieScenePropertyTrackExtensions::StaticClass());
	BindingTagToolsetRegistration.Emplace(UMovieSceneBindingTagExtensions::StaticClass());
	SectionToolsetRegistration.Emplace(UMovieSceneSectionExtensions::StaticClass());
	SectionEasingToolsetRegistration.Emplace(UMovieSceneSectionEasingExtensions::StaticClass());
	SequenceToolsetRegistration.Emplace(UMovieSceneSequenceExtensions::StaticClass());
	BindingToolsetRegistration.Emplace(UMovieSceneBindingExtensions::StaticClass());
	FloatVectorTrackToolsetRegistration.Emplace(UMovieSceneFloatVectorTrackExtensions::StaticClass());
	DoubleVectorTrackToolsetRegistration.Emplace(UMovieSceneDoubleVectorTrackExtensions::StaticClass());
	TimeWarpToolsetRegistration.Emplace(UMovieSceneTimeWarpExtensions::StaticClass());
}

void FSequencerScriptingEditorModule::ShutdownModule()
{
	DoubleVectorTrackToolsetRegistration.Reset();
	FloatVectorTrackToolsetRegistration.Reset();
	TimeWarpToolsetRegistration.Reset();
	BindingToolsetRegistration.Reset();
	SequenceToolsetRegistration.Reset();
	SectionToolsetRegistration.Reset();
	SectionEasingToolsetRegistration.Reset();
	BindingTagToolsetRegistration.Reset();
	PropertyTrackToolsetRegistration.Reset();
	TrackToolsetRegistration.Reset();
	FolderToolsetRegistration.Reset();
	ConditionToolsetRegistration.Reset();
	EventTrackToolsetRegistration.Reset();
	SequencerToolsRegistration.Reset();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSequencerScriptingEditorModule, SequencerScriptingEditor)
