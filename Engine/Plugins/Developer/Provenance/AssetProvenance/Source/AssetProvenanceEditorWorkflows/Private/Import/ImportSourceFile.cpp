// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Import/ImportSourceFile.h"

#include "EditorFramework/AssetImportData.h"
#include "Factories/Factory.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Object.h"
#include "UObject/Package.h"

namespace UE::AssetProvenanceEditorWorkflows::ImportSourceFileDetail
{
/**
 * @return The first source file InAsset's import data names, or unset if it names none.
 *
 * Read from the asset registry tag every importable class reports its import data under, so no class needs code of its
 * own. Same approach as the editor's auto reimport, whose helper for it is private to UnrealEd.
 */
static TOptional<FString> ReadFirstSourceFile(UObject& InAsset)
{
	FAssetRegistryTagsContextData TagsContext(&InAsset, EAssetRegistryTagsCaller::Uncategorized);
	InAsset.GetAssetRegistryTags(TagsContext);

	const UObject::FAssetRegistryTag* const Tag = TagsContext.Tags.Find(UObject::SourceFileTagName());
	const TOptional<FAssetImportInfo> ImportInfo = Tag ? FAssetImportInfo::FromJson(Tag->Value) : TOptional<FAssetImportInfo>();
	if (!ImportInfo || ImportInfo->SourceFiles.IsEmpty())
	{
		return {};
	}

	return UAssetImportData::ResolveImportFilename(ImportInfo->SourceFiles[0].RelativeFilename, InAsset.GetPackage());
}
}

namespace UE::AssetProvenanceEditorWorkflows
{
TOptional<FString> ResolveImportSourceFile(const UFactory* InFactory, UObject& InAsset)
{
	// Only set while the factory is importing, which includes the post import broadcast.
	const FString FactoryFile = InFactory ? UFactory::GetCurrentFilename() : FString();
	if (!FactoryFile.IsEmpty())
	{
		return FactoryFile;
	}

	return ImportSourceFileDetail::ReadFirstSourceFile(InAsset);
}
}
