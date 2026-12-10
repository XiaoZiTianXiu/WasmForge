// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Build.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Templates/SharedPointer.h"

namespace UE::AssetProvenanceUI::Tests
{
/** A manifest that says only what a test sets: its title, and which of its actions were done by AI. */
class FFakeGenericManifestReader : public AssetProvenance::IGenericManifestReader
{
public:

	TOptional<FString> Title;

	/** One entry per action. */
	TArray<bool> ActionIsByAI;

	/** What every action says about itself. */
	AssetProvenance::FBaseActionData ActionData;

	virtual TOptional<FString> GetTitle() const override
	{
		return Title;
	}

	virtual int32 NumActions() const override
	{
		return ActionIsByAI.Num();
	}

	virtual AssetProvenance::EProvenanceActionType GetActionType(int32 InIndex) const override
	{
		return AssetProvenance::EProvenanceActionType::Unknown;
	}

	virtual AssetProvenance::FBaseActionData GetActionData(int32 InIndex) const override
	{
		return ActionData;
	}

	virtual bool IsActionByAI(int32 InIndex) const override
	{
		return ActionIsByAI.IsValidIndex(InIndex) && ActionIsByAI[InIndex];
	}

	virtual TArray<AssetProvenance::FGenericIngredientData> GetIngredients(int32 InIndex) const override
	{
		return {};
	}

	virtual TOptional<AssetProvenance::ECreationSourceType> GetCreationType(int32 InIndex) const override
	{
		return {};
	}

	virtual TOptional<AssetProvenance::EHumanEditType> GetHumanEditType(int32 InIndex) const override
	{
		return {};
	}

	virtual TOptional<AssetProvenance::EGenerativeEditType> GetGenerativeEditType(int32 InIndex) const override
	{
		return {};
	}

	virtual TOptional<AssetProvenance::EPlacedSourceType> GetPlacedSourceType(int32 InIndex) const override
	{
		return {};
	}

	virtual TArray<AssetProvenance::FAIUsageDisclosure> GetAIUsageDisclosures() const override
	{
		return {};
	}
};

/**
 * A store whose shape a test lays out: how many manifests, which is active, and each one's parent. Every manifest reads
 * as written elsewhere, so only the generic view is exercised.
 */
class FFakeProvenanceReader : public AssetProvenance::IProvenanceReader
{
public:

	int32 ActiveIndex = INDEX_NONE;

	/** One entry per manifest, holding that manifest's parent index or INDEX_NONE. */
	TArray<int32> Parents;

	/** A manifest with no entry here cannot be read, as a malformed store's would not be. */
	TMap<int32, TSharedRef<FFakeGenericManifestReader>> Manifests;

	virtual int32 NumManifests() const override
	{
		return Parents.Num();
	}

	virtual int32 GetActiveManifestIndex() const override
	{
		return ActiveIndex;
	}

	virtual int32 GetParentManifestIndex(int32 InIndex) const override
	{
		return Parents.IsValidIndex(InIndex) ? Parents[InIndex] : INDEX_NONE;
	}

	virtual bool IsUnrealGeneratedManifest(int32 InIndex) const override
	{
		return false;
	}

	virtual const AssetProvenance::IGenericManifestReader* GetGenericManifestReader(int32 InIndex) const override
	{
		const TSharedRef<FFakeGenericManifestReader>* const Manifest = Manifests.Find(InIndex);
		return Manifest ? &Manifest->Get() : nullptr;
	}

	virtual const AssetProvenance::IUnrealManifestReader* GetUnrealManifestReader(int32 InIndex) const override
	{
		return nullptr;
	}

	/** Gives every manifest a readable entry, each with the given actions. */
	void MakeAllReadable(const TArray<bool>& InActionIsByAI = {})
	{
		for (int32 Index = 0; Index < Parents.Num(); ++Index)
		{
			TSharedRef<FFakeGenericManifestReader> Manifest = MakeShared<FFakeGenericManifestReader>();
			Manifest->ActionIsByAI = InActionIsByAI;
			Manifests.Add(Index, Manifest);
		}
	}
};
}

#endif // WITH_DEV_AUTOMATION_TESTS
