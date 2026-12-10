// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sections/MovieSceneDataLayerSection.h"
#include "MovieSceneTracksComponentTypes.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"

#include "AssetRegistry/AssetData.h"

#if WITH_EDITOR
#include "DataLayer/DataLayerEditorSubsystem.h"
#include "WorldPartition/DataLayer/ExternalDataLayerAsset.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneDataLayerSection)

UMovieSceneDataLayerSection::UMovieSceneDataLayerSection(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	DesiredState = EDataLayerRuntimeState::Activated;
	PrerollState = EDataLayerRuntimeState::Activated;
	bFlushOnActivated = true;
	bFlushOnUnload = false;
	EvalOptions.EnableAndSetCompletionMode(EMovieSceneCompletionMode::RestoreState);
}

EDataLayerRuntimeState UMovieSceneDataLayerSection::GetDesiredState() const
{
	return DesiredState;
}

void UMovieSceneDataLayerSection::SetDesiredState(EDataLayerRuntimeState InDesiredState)
{
	DesiredState = InDesiredState;
}

EDataLayerRuntimeState UMovieSceneDataLayerSection::GetPrerollState() const
{
	return PrerollState;
}

void UMovieSceneDataLayerSection::SetPrerollState(EDataLayerRuntimeState InPrerollState)
{
	PrerollState = InPrerollState;
}

bool UMovieSceneDataLayerSection::GetFlushOnActivated() const
{
	return bFlushOnActivated;
}

void UMovieSceneDataLayerSection::SetFlushOnActivated(bool bInFlushOnActivated)
{
	bFlushOnActivated = bInFlushOnActivated;
}

bool UMovieSceneDataLayerSection::GetFlushOnUnload() const
{
	return bFlushOnUnload;
}

void UMovieSceneDataLayerSection::SetFlushOnUnload(bool bInFlushOnUnload)
{
	bFlushOnUnload = bInFlushOnUnload;
}

bool UMovieSceneDataLayerSection::ShouldFilterDataLayerAsset(const FAssetData& AssetData) const
{
#if WITH_EDITOR
	if (!AssetData.IsInstanceOf<UExternalDataLayerAsset>())
	{
		return false;
	}

	// An injected External Data Layer is necessarily loaded, so an unresolvable path is already grounds for rejection.
	// FindObject therefore avoids loading every candidate asset just to discover it is unusable.
	const UExternalDataLayerAsset* ExternalDataLayerAsset = FindObject<UExternalDataLayerAsset>(nullptr, *AssetData.GetObjectPathString());
	if (!ExternalDataLayerAsset)
	{
		return true;
	}

	// Having an instance in the world is the condition the Data Layers Outliner tree itself displays, and it subsumes the
	// individual injection requirements: an inactive Game Feature Plugin, a world that is not partitioned, an unsaved world
	// and a project injection policy that rejects the layer all leave it without an instance.
	const UDataLayerEditorSubsystem* DataLayerEditorSubsystem = UDataLayerEditorSubsystem::Get();
	return !DataLayerEditorSubsystem || !DataLayerEditorSubsystem->GetDataLayerInstance(ExternalDataLayerAsset);
#else
	return false;
#endif
}

void UMovieSceneDataLayerSection::ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity)
{
	using namespace UE::MovieScene;

	FMovieSceneDataLayerComponentData ComponentData{decltype(FMovieSceneDataLayerComponentData::Section)(this) };

	OutImportedEntity->AddBuilder(
		FEntityBuilder()
		.Add(FMovieSceneTracksComponentTypes::Get()->DataLayer, ComponentData)
	);
}

