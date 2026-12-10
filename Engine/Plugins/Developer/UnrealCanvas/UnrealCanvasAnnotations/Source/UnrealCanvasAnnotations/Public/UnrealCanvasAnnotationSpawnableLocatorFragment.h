// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "UniversalObjectLocatorFwd.h"
#include "UnrealCanvasAnnotationSpawnableLocatorFragment.generated.h"

class UMovieSceneSequence;

/**
 * Locates an object that a sequence spawned, through a player of the sequence in the context's world.
 * Resolves to each new spawn of the same binding. Resolves to nothing while no player has it spawned.
 */
USTRUCT()
struct FUnrealCanvasAnnotationSpawnableLocatorFragment
{
	GENERATED_BODY()

	/** Sequence that holds the spawnable binding. */
	UPROPERTY()
	TSoftObjectPtr<UMovieSceneSequence> Sequence;

	/** ID of the spawnable binding in Sequence. */
	UPROPERTY()
	FGuid BindingID;

	/** Index of the binding reference that spawned the object. */
	UPROPERTY()
	int32 BindingIndex = 0;

	/** Handle of this fragment type. The module sets it when it registers the type. */
	UNREALCANVASANNOTATIONS_API static UE::UniversalObjectLocator::TFragmentTypeHandle<FUnrealCanvasAnnotationSpawnableLocatorFragment> FragmentType;

	/** Returns the object that the binding has spawned in the context's world, or null when it has spawned none. */
	UE::UniversalObjectLocator::FResolveResult Resolve(const UE::UniversalObjectLocator::FResolveParams& Params) const;

	/** Fills this fragment from the object. Succeeds only when a sequence player in the context's world spawned it. */
	UE::UniversalObjectLocator::FInitializeResult Initialize(const UE::UniversalObjectLocator::FInitializeParams& Params);

	/** Writes the binding id, the binding index and the sequence path, separated by commas. */
	void ToString(FStringBuilderBase& OutStringBuilder) const;

	/** Reads the text that ToString writes. */
	UE::UniversalObjectLocator::FParseStringResult TryParseString(FStringView InString, const UE::UniversalObjectLocator::FParseStringParams& Params);

	/** Returns the name of the locator editor that shows this fragment. The AllowedLocators of a locator property must list it. */
	static FName GetPrimaryEditorType() { return FName("SequenceSpawnable"); }

	/** Returns 0, so a locator uses this type only when a caller adds it explicitly. */
	static uint32 ComputePriority(const UObject* Object, const UObject* Context);

	friend bool operator==(const FUnrealCanvasAnnotationSpawnableLocatorFragment& A, const FUnrealCanvasAnnotationSpawnableLocatorFragment& B)
	{
		return A.Sequence == B.Sequence && A.BindingID == B.BindingID && A.BindingIndex == B.BindingIndex;
	}

	friend uint32 GetTypeHash(const FUnrealCanvasAnnotationSpawnableLocatorFragment& Fragment)
	{
		return HashCombine(HashCombine(GetTypeHash(Fragment.Sequence), GetTypeHash(Fragment.BindingID)), ::GetTypeHash(Fragment.BindingIndex));
	}
};

template<>
struct TStructOpsTypeTraits<FUnrealCanvasAnnotationSpawnableLocatorFragment> : public TStructOpsTypeTraitsBase2<FUnrealCanvasAnnotationSpawnableLocatorFragment>
{
	enum
	{
		WithIdenticalViaEquality = true,
	};
};
