// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/VariablePickerContainers.h"

#include "AnimNextRigVMAsset.h"
#include "Containers/Set.h"
#include "Engine/Blueprint.h"
#include "UAFAssetRegistryDataVersion.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Class.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/VariablePickerArgs.h"

namespace UE::UAF::Editor
{

FVariablePickerContainer::FVariablePickerContainer(const FText& InDisplayName, const FText& InTooltipText, const FSoftObjectPath& InOwnerPath, const FAssetData& InAssetData,
	TConstArrayView<FPropertyBagPropertyDesc> InPropertyDescs)
	: DisplayName(InDisplayName)
	, TooltipText(InTooltipText)
	, OwnerPath(InOwnerPath)
	, AssetData(InAssetData)
	, PropertyBag(MakeUnique<FInstancedPropertyBag>())
{
	PropertyBag->AddProperties(InPropertyDescs);
}

static FSoftObjectPath GetAssetOwnerPath(const FAssetData& InAssetData)
{
	const UClass* AssetClass = InAssetData.GetClass(EResolveClass::Yes);
	if (AssetClass != nullptr && AssetClass->IsChildOf(UBlueprint::StaticClass()))
	{
		// References point at the generated class, whose path is the blueprint path plus _C.
		// Building the path avoids loading the asset.
		return FSoftObjectPath(InAssetData.GetObjectPathString() + TEXT("_C"));
	}
	return InAssetData.ToSoftObjectPath();
}

// Adds the variable InExport declares to OutPropertyDescs if a picker configured with InArgs offers it.
static void AddPickableVariable(const FVariablePickerArgs& InArgs, EAnimNextExportedVariableFlags InInclusionFilter, EAnimNextExportedVariableFlags InExclusionFilter,
	const FAnimNextExport& InExport, const FSoftObjectPath& InOwnerPath, TArray<FPropertyBagPropertyDesc>& OutPropertyDescs)
{
	const FAnimNextVariableDeclarationData* VariableEntry = InExport.Data.GetPtr<FAnimNextVariableDeclarationData>();
	if (VariableEntry == nullptr)
	{
		return;
	}

	const EAnimNextExportedVariableFlags Flags = static_cast<EAnimNextExportedVariableFlags>(VariableEntry->Flags);
	if (!InArgs.IsScopeAllowed(Flags)
		|| !EnumHasAllFlags(Flags, InInclusionFilter)
		|| EnumHasAnyFlags(Flags, InExclusionFilter)
		|| InExport.Identifier == NAME_None
		|| !VariableEntry->Type.IsValid())
	{
		return;
	}

	const FAnimNextSoftVariableReference VariableReference = FAnimNextSoftVariableReference::FromName(InExport.Identifier, InOwnerPath);
	if (InArgs.OnFilterVariable.IsBound() && InArgs.OnFilterVariable.Execute(VariableReference) == EFilterVariableResult::Exclude)
	{
		return;
	}

	bool bPassesTypeFilter = InArgs.IsPickableType(VariableEntry->Type);
	if (!bPassesTypeFilter && InArgs.AllowsStructExpansion() && VariableEntry->Type.GetValueType() == EPropertyBagPropertyType::Struct)
	{
		if (const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(VariableEntry->Type.GetValueTypeObject()))
		{
			// Without sub-property picking the struct row itself must still pass the type filter.
			const bool bStructPassesFilter = InArgs.OnSubPropertyVariablePicked.IsBound()
				|| !InArgs.OnFilterVariableType.IsBound()
				|| InArgs.OnFilterVariableType.Execute(VariableEntry->Type) == EFilterVariableResult::Include;
			bPassesTypeFilter = bStructPassesFilter && InArgs.HasPickableStructMember(ScriptStruct);
		}
	}

	if (bPassesTypeFilter)
	{
		OutPropertyDescs.Emplace(InExport.Identifier, VariableEntry->Type.GetContainerType(), VariableEntry->Type.GetValueType(), VariableEntry->Type.GetValueTypeObject());
	}
}

TArray<FVariablePickerContainer> GatherVariablePickerContainers(const FVariablePickerArgs& InArgs)
{
	TArray<FVariablePickerContainer> Containers;

	EAnimNextExportedVariableFlags FlagInclusionFilter = InArgs.FlagInclusionFilter;
	EAnimNextExportedVariableFlags FlagExclusionFilter = InArgs.FlagExclusionFilter;
	InArgs.OnGetIncludeExcludeFilter.ExecuteIfBound(FlagInclusionFilter, FlagExclusionFilter);

	const bool bRequiresOutputFlags = EnumHasAnyFlags(FlagInclusionFilter, EAnimNextExportedVariableFlags::Output) || InArgs.RequiresOutputFlags();
	const bool bRequiresScopeFlags = bRequiresOutputFlags
		|| EnumHasAnyFlags(FlagInclusionFilter | FlagExclusionFilter, EAnimNextExportedVariableFlags::Input)
		|| InArgs.RequiresScopeFlags();
	const UncookedOnly::FUAFAssetRegistryDataVersion::Type RequiredScopeVersion = bRequiresOutputFlags
		? UncookedOnly::FUAFAssetRegistryDataVersion::VariableDeclarationExportsIncludeOutput
		: UncookedOnly::FUAFAssetRegistryDataVersion::VariableDeclarationExportsIncludeScope;

	TMap<FAssetData, FAnimNextAssetRegistryExports> Exports;
	if (!UncookedOnly::FUtils::GetExportsOfTypeFromAssetRegistry<FAnimNextVariableDeclarationData>(Exports))
	{
		return Containers;
	}

	// Several assets can use the same struct, so its rows come from the struct itself.
	TSet<FSoftObjectPath> StructPaths;

	for (TPair<FAssetData, FAnimNextAssetRegistryExports>& ExportPair : Exports)
	{
		// Older exports attribute native struct members to the asset that uses the struct.
		// Only a loaded asset can refresh them, and only one that uses a struct needs to.
		const UUAFRigVMAsset* LoadedAsset = Cast<UUAFRigVMAsset>(ExportPair.Key.FastGetAsset(false));
		const bool bUsesNativeStructs = LoadedAsset != nullptr && !LoadedAsset->GetReferencedVariableStructs().IsEmpty();
		const UncookedOnly::FUAFAssetRegistryDataVersion::Type RequiredVersion = bUsesNativeStructs
			? UncookedOnly::FUAFAssetRegistryDataVersion::VariableDeclarationExportsIncludeOwnerStruct
			: RequiredScopeVersion;
		if ((bRequiresScopeFlags || bUsesNativeStructs) && UncookedOnly::FUtils::GetAssetRegistryDataVersion(ExportPair.Key) < RequiredVersion)
		{
			FAnimNextAssetRegistryExports VersionedExports;
			if (UncookedOnly::FUtils::GetAssetExportsAtVersion(ExportPair.Key, RequiredVersion, /*bLoadIfStale=*/ false, VersionedExports))
			{
				ExportPair.Value = MoveTemp(VersionedExports);
			}
		}

		TArray<FPropertyBagPropertyDesc> PropertyDescs;
		PropertyDescs.Reserve(ExportPair.Value.Exports.Num());
		for (const FAnimNextExport& Export : ExportPair.Value.Exports)
		{
			const FAnimNextVariableDeclarationData* VariableEntry = Export.Data.GetPtr<FAnimNextVariableDeclarationData>();
			if (VariableEntry != nullptr && !VariableEntry->OwnerStruct.IsNull())
			{
				StructPaths.Add(VariableEntry->OwnerStruct);
				continue;
			}
			AddPickableVariable(InArgs, FlagInclusionFilter, FlagExclusionFilter, Export, ExportPair.Key.ToSoftObjectPath(), PropertyDescs);
		}

		if (PropertyDescs.Num() > 0)
		{
			Containers.Emplace(FText::FromName(ExportPair.Key.AssetName), FText::FromString(ExportPair.Key.GetObjectPathString()), GetAssetOwnerPath(ExportPair.Key),
				ExportPair.Key, PropertyDescs);
		}
	}

	for (const FSoftObjectPath& StructPath : StructPaths)
	{
		// A struct removed from code offers nothing.
		const UScriptStruct* Struct = Cast<UScriptStruct>(StructPath.ResolveObject());
		if (Struct == nullptr)
		{
			continue;
		}

		TSet<FAnimNextExport> StructExports;
		UncookedOnly::FUtils::GetStructVariableExports(Struct, StructExports);

		TArray<FPropertyBagPropertyDesc> PropertyDescs;
		for (const FAnimNextExport& Export : StructExports)
		{
			AddPickableVariable(InArgs, FlagInclusionFilter, FlagExclusionFilter, Export, StructPath, PropertyDescs);
		}

		if (PropertyDescs.Num() > 0)
		{
			Containers.Emplace(Struct->GetDisplayNameText(), FText::FromString(StructPath.ToString()), StructPath, FAssetData(), PropertyDescs);
		}
	}

	return Containers;
}

}
