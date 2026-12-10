// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAnnotationSpawnableLocatorEditor.h"

#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "Styling/AppStyle.h"
#include "UniversalObjectLocatorFragment.h"
#include "UniversalObjectLocatorFragmentTypeHandle.h"
#include "UnrealCanvasAnnotationSpawnableLocatorFragment.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasAnnotationSpawnableLocatorEditor"

namespace
{
	/** Returns the spawnable payload of InFragment, or null when InFragment is null. */
	const FUnrealCanvasAnnotationSpawnableLocatorFragment* GetPayload(const FUniversalObjectLocatorFragment* InFragment)
	{
		return InFragment ? InFragment->GetPayloadAs(FUnrealCanvasAnnotationSpawnableLocatorFragment::FragmentType) : nullptr;
	}
}

UE::UniversalObjectLocator::ELocatorFragmentEditorType FUnrealCanvasAnnotationSpawnableLocatorEditor::GetLocatorFragmentEditorType() const
{
	return UE::UniversalObjectLocator::ELocatorFragmentEditorType::Absolute;
}

bool FUnrealCanvasAnnotationSpawnableLocatorEditor::IsDragSupported(TSharedPtr<FDragDropOperation> InDragOperation, UObject* InContext) const
{
	return false;
}

UObject* FUnrealCanvasAnnotationSpawnableLocatorEditor::ResolveDragOperation(TSharedPtr<FDragDropOperation> InDragOperation, UObject* InContext) const
{
	return nullptr;
}

FText FUnrealCanvasAnnotationSpawnableLocatorEditor::GetDisplayText(const FUniversalObjectLocatorFragment* InFragment) const
{
	const FUnrealCanvasAnnotationSpawnableLocatorFragment* Payload = GetPayload(InFragment);
	if (!Payload)
	{
		return LOCTEXT("TypeName", "Sequence Spawnable");
	}

	// The binding name is only known while the sequence is loaded. Showing it never loads the sequence.
	const UMovieSceneSequence* Sequence = Payload->Sequence.Get();
	const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	FText BindingName = MovieScene ? MovieScene->GetObjectDisplayName(Payload->BindingID) : FText::GetEmpty();
	if (BindingName.IsEmpty())
	{
		BindingName = LOCTEXT("UnnamedBinding", "Spawnable");
	}
	return FText::Format(LOCTEXT("DisplayText", "{0} ({1})"), BindingName, FText::FromString(Payload->Sequence.GetAssetName()));
}

FText FUnrealCanvasAnnotationSpawnableLocatorEditor::GetDisplayTooltip(const FUniversalObjectLocatorFragment* InFragment) const
{
	const FUnrealCanvasAnnotationSpawnableLocatorFragment* Payload = GetPayload(InFragment);
	if (!Payload)
	{
		return LOCTEXT("TypeTooltip", "An actor that a sequence spawns. Annotate a spawned actor to set it.");
	}
	return FText::Format(LOCTEXT("DisplayTooltip", "Spawned by {0}"), FText::FromString(Payload->Sequence.ToString()));
}

FSlateIcon FUnrealCanvasAnnotationSpawnableLocatorEditor::GetDisplayIcon(const FUniversalObjectLocatorFragment* InFragment) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.LevelSequence");
}

FUniversalObjectLocatorFragment FUnrealCanvasAnnotationSpawnableLocatorEditor::MakeDefaultLocatorFragment() const
{
	return FUniversalObjectLocatorFragment(FUnrealCanvasAnnotationSpawnableLocatorFragment::FragmentType);
}

#undef LOCTEXT_NAMESPACE
