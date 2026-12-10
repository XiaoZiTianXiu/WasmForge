// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperCrossRigPairFinder.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/SkeletalMesh.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorLog.h"
#include "UObject/Package.h"

double FRigMapperCrossRigPairFinder::ComputeCoverage(const TArray<FString>& InNames, const FRigMapperNameSet& InAvailableNames)
{
	if (InNames.IsEmpty())
	{
		// Nothing to cover is not full coverage - it is undefined. Reporting 0.0 keeps an empty definition
		// from sorting above a real partial match.
		return 0.0;
	}

	int32 FoundCount = 0;
	for (const FString& Name : InNames)
	{
		if (InAvailableNames.Contains(Name))
		{
			++FoundCount;
		}
	}

	return static_cast<double>(FoundCount) / static_cast<double>(InNames.Num());
}

TArray<FRigMapperDefinitionMatch> FRigMapperCrossRigPairFinder::FindDefinitionsForPair(
	const FRigMapperRigDescriptor& SourceRig,
	const FRigMapperRigDescriptor& TargetRig,
	double InMinOverallCoverage)
{
	TArray<FRigMapperDefinitionMatch> Matches;

	if (!SourceRig.IsValid() || !TargetRig.IsValid())
	{
		return Matches;
	}

	// Only drivable names can appear in a definition's Inputs or Outputs, so scoring against bones would
	// only ever inflate coverage with names the definition could not have referenced.
	const TArray<FString> SourceNameList = SourceRig.GetElementNames(true);
	const TArray<FString> TargetNameList = TargetRig.GetElementNames(true);
	const FRigMapperNameSet SourceNames(SourceNameList);
	const FRigMapperNameSet TargetNames(TargetNameList);

	const FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));

	TArray<FAssetData> DefinitionAssets;
	AssetRegistryModule.Get().GetAssetsByClass(URigMapperDefinition::StaticClass()->GetClassPathName(), DefinitionAssets);

	for (const FAssetData& AssetData : DefinitionAssets)
	{
		// Before the load below: a definition the user cannot see is neither loaded nor offered as a match.
		if (!UE::RigMapper::AssetAccess::IsAssetVisible(AssetData))
		{
			continue;
		}

		// Loading is unavoidable: Inputs and Outputs are not exposed as asset registry tags, so coverage
		// cannot be computed from metadata alone. Non-const because TSoftObjectPtr's constructor from a
		// raw pointer is templated on a non-const object type.
		URigMapperDefinition* Definition = Cast<URigMapperDefinition>(AssetData.GetAsset());
		if (!Definition)
		{
			continue;
		}

		// NullOutputs are target curves the definition deliberately discards rather than writes - still
		// evidence it was built with that target curve in mind, so they count toward target coverage too.
		TArray<FString> OutputNames;
		Definition->Outputs.GetKeys(OutputNames);
		OutputNames.Append(Definition->NullOutputs);

		FRigMapperDefinitionMatch Match;
		Match.Definition = Definition;
		Match.SourceCoverage = ComputeCoverage(Definition->Inputs, SourceNames);
		Match.TargetCoverage = ComputeCoverage(OutputNames, TargetNames);
		Match.OverallCoverage = FMath::Min(Match.SourceCoverage, Match.TargetCoverage);

		if (Match.OverallCoverage > InMinOverallCoverage)
		{
			Matches.Add(Match);
		}
	}

	Matches.Sort([](const FRigMapperDefinitionMatch& InLeft, const FRigMapperDefinitionMatch& InRight)
	{
		return InLeft.OverallCoverage > InRight.OverallCoverage;
	});

	return Matches;
}

FString FRigMapperCrossRigPairFinder::BuildDraftAssetName(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig)
{
	const FString SourceMeshName = FPackageName::ObjectPathToObjectName(SourceRig.SkeletalMesh.ToString());
	const FString TargetMeshName = FPackageName::ObjectPathToObjectName(TargetRig.SkeletalMesh.ToString());

	FString AssetName = FString::Printf(TEXT("%s_%s_RigMapper"), *SourceMeshName, *TargetMeshName);

	// Mesh names are usually already legal, but they are user-authored and a definition asset that cannot
	// be saved is a worse failure than a slightly renamed one.
	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
	AssetTools.SanitizeName(AssetName);

	return AssetName;
}

URigMapperDefinition* FRigMapperCrossRigPairFinder::CreateDraftDefinition(
	const FRigMapperRigDescriptor& SourceRig,
	const FRigMapperRigDescriptor& TargetRig,
	const FString& InPackagePath)
{
	if (!SourceRig.IsValid() || !TargetRig.IsValid())
	{
		UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: one or both rig descriptors are invalid.");
		return nullptr;
	}

	if (InPackagePath.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: no package path was given.");
		return nullptr;
	}

	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();

	FString PackageName;
	FString AssetName;
	AssetTools.CreateUniqueAssetName(InPackagePath / BuildDraftAssetName(SourceRig, TargetRig), FString(), PackageName, AssetName);

	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanCreateAsset(PackageName + TEXT(".") + AssetName, *URigMapperDefinition::StaticClass(), AccessError))
	{
		UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: %ls", *AccessError);
		return nullptr;
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: failed to create package '%ls'.", *PackageName);
		return nullptr;
	}

	// NewObject rather than IAssetTools::CreateAsset because RigMapperDefinition has no UFactory - there is
	// no way to create one from the content browser today, so there is none to pass.
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(
		Package,
		*AssetName,
		RF_Public | RF_Standalone | RF_Transactional);

	if (!Definition)
	{
		UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: failed to construct '%ls'.", *AssetName);
		return nullptr;
	}

	// The mesh pair is stored on the draft below, so both meshes must pass the reference check a preview mesh change does.
	// The check needs the referencing asset, so it runs once the definition exists, before it is registered.
	for (const FSoftObjectPath& MeshPath : { SourceRig.SkeletalMesh, TargetRig.SkeletalMesh })
	{
		if (!UE::RigMapper::AssetAccess::CanReferenceAsset(Definition, MeshPath, AccessError))
		{
			UE_LOGF(LogRigMapperEditor, Warning, "Cannot create a draft definition: %ls", *AccessError);
			Definition->ClearFlags(RF_Public | RF_Standalone);
			Definition->MarkAsGarbage();
			return nullptr;
		}
	}

	/**
	 * Populate through the definition's own API rather than assigning Inputs/Outputs directly. These are
	 * the same calls the "Populate from Mesh" toolbar buttons make, so they also clear the definitions
	 * cache, broadcast OnRigMapperDefinitionCreated and mark the definition unvalidated - a draft built
	 * here is therefore indistinguishable from one a human populated by hand.
	 */
	TArray<FName> SourceCurveNames;
	for (const FString& Name : SourceRig.GetElementNames(true))
	{
		SourceCurveNames.Add(FName(*Name));
	}

	TArray<FName> TargetCurveNames;
	for (const FString& Name : TargetRig.GetElementNames(true))
	{
		TargetCurveNames.Add(FName(*Name));
	}

	Definition->LoadInputsFromSkeletalMesh(SourceCurveNames);
	Definition->LoadOutputsFromSkeletalMesh(TargetCurveNames);

#if WITH_EDITORONLY_DATA
	// The selected mesh pair is part of the draft's authoring identity as well as its initial channel
	// inventory. Persisting both paths lets the definition editor open with the same pair selected.
	Definition->SourceSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(SourceRig.SkeletalMesh);
	Definition->TargetSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(TargetRig.SkeletalMesh);
#endif

	FAssetRegistryModule::AssetCreated(Definition);
	Package->MarkPackageDirty();

	UE_LOGF(
		LogRigMapperEditor,
		Log,
		"Created draft RigMapperDefinition '%ls' with %d inputs and %d outputs.",
		*AssetName,
		Definition->Inputs.Num(),
		Definition->Outputs.Num());

	return Definition;
}
