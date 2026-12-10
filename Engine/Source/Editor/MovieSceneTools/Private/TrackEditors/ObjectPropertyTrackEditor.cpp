// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TrackEditors/ObjectPropertyTrackEditor.h"

#include "AssetToolsModule.h"
#include "Channels/MovieSceneObjectPathChannel.h"
#include "HAL/PlatformCrt.h"
#include "IAssetTools.h"
#include "IAssetTypeActions.h"
#include "KeyPropertyParams.h"
#include "Math/Color.h"
#include "Modules/ModuleManager.h"
#include "MovieSceneFwd.h"
#include "PropertyPath.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "UObject/Class.h"
#include "UObject/Field.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakFieldPtr.h"

class ISequencer;
class ISequencerTrackEditor;
class UMovieSceneSection;
class UObject;


#define LOCTEXT_NAMESPACE "ObjectPropertyTrackEditor"


FObjectPropertyTrackEditor::FObjectPropertyTrackEditor(TSharedRef<ISequencer> InSequencer)
	: FPropertyTrackEditor(InSequencer, GetAnimatedPropertyTypes())
{}

TSharedRef<ISequencerTrackEditor> FObjectPropertyTrackEditor::CreateTrackEditor(TSharedRef<ISequencer> OwningSequencer)
{
	return MakeShared<FObjectPropertyTrackEditor>(OwningSequencer);
}

FText FObjectPropertyTrackEditor::GetDisplayName() const
{
	return LOCTEXT("ObjectPropertyTrackEditor_DisplayName", "Object Property");
}

void FObjectPropertyTrackEditor::GenerateKeysFromPropertyChanged(const FPropertyChangedParams& PropertyChangedParams, UMovieSceneSection* SectionToKey, FGeneratedTrackKeys& OutGeneratedKeys)
{
	// Resolve the property actually being keyed (following arrays/structs to the leaf element) along with
	// its value address. Verify it is an object property before attempting to get the value - this prevents
	// a crash when a non-object property (e.g., FInterfaceProperty) is incorrectly routed to this track
	// editor, as the type size assertion in GetPropertyValue would fail.
	const TPair<const FProperty*, void*> LeafPropertyAndAddress = PropertyChangedParams.GetLeafPropertyAndValueAddress();
	const FProperty* LeafProperty = LeafPropertyAndAddress.Key;
	const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(LeafProperty);
	if (!ObjectProperty)
	{
		UE_LOGF(LogMovieScene, Warning, "FObjectPropertyTrackEditor::GenerateKeysFromPropertyChanged called with non-object property type");
		return;
	}

	// A soft object property resolves to null whenever its target asset is not currently loaded, so
	// reading it as a raw UObject* (GetPropertyValue<UObject*>()) would key an empty reference. Capture
	// the soft object path instead - it is valid regardless of load state and is stored by the object
	// path channel as a soft reference.
	if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(ObjectProperty))
	{
		const FSoftObjectPath SoftPath = SoftObjectProperty->GetPropertyValue(LeafPropertyAndAddress.Value).ToSoftObjectPath();
		OutGeneratedKeys.Add(FMovieSceneChannelValueSetter::Create<FMovieSceneObjectPathChannel>(0, FMovieSceneObjectPathChannelKeyValue(SoftPath), true));
		return;
	}

	UObject* Existing = PropertyChangedParams.GetPropertyValue<UObject*>();
	OutGeneratedKeys.Add(FMovieSceneChannelValueSetter::Create<FMovieSceneObjectPathChannel>(0, Existing, true));
}

void FObjectPropertyTrackEditor::InitializeNewTrack(UMovieSceneObjectPropertyTrack* NewTrack, FPropertyChangedParams PropertyChangedParams)
{
	FPropertyTrackEditor::InitializeNewTrack(NewTrack, PropertyChangedParams);

	const FObjectPropertyBase* KeyedProperty = CastField<FObjectPropertyBase>(PropertyChangedParams.PropertyPath.GetLeafMostProperty().Property.Get());
	if (KeyedProperty)
	{
		NewTrack->PropertyClass = KeyedProperty->PropertyClass;

		if (KeyedProperty->HasAllPropertyFlags(CPF_UObjectWrapper))
		{
			const FClassProperty* ClassProperty = CastField<FClassProperty>(KeyedProperty);
			if (ClassProperty)
			{
				NewTrack->PropertyClass = ClassProperty->MetaClass;
				NewTrack->bClassProperty = true;
			}
		}

		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
		TArray< TWeakPtr<IAssetTypeActions> > AssetTypeActions;
		AssetToolsModule.Get().GetAssetTypeActionsList(AssetTypeActions);

		TSharedPtr<IAssetTypeActions> ClosestActions;

		// Find asset type actions that are either the same as the property class, or the closest base class
		for (TWeakPtr<IAssetTypeActions> WeakActions : AssetTypeActions)
		{
			TSharedPtr<IAssetTypeActions> Actions = WeakActions.Pin();
			if (Actions.IsValid())
			{
				UClass* SupportedClass = Actions->GetSupportedClass();
				if (SupportedClass)
				{
					// If we've found an exact match, just apply the color immediately
					if (NewTrack->PropertyClass == SupportedClass)
					{
						ClosestActions = Actions;
						break;
					}
					// If the property class is derived from the supported class, we can use it
					if (NewTrack->PropertyClass->IsChildOf(SupportedClass))
					{
						// Only assign the actions if they are currently null, or the supported class is a child of the existing ones
						if (!ClosestActions.IsValid() || SupportedClass->IsChildOf(ClosestActions->GetSupportedClass()))
						{
							ClosestActions = Actions;
						}
					}
				}
			}
		}

		if (ClosestActions.IsValid())
		{
			NewTrack->SetColorTint(ClosestActions->GetTypeColor().WithAlpha(75));
		}
	}
}

#undef LOCTEXT_NAMESPACE
