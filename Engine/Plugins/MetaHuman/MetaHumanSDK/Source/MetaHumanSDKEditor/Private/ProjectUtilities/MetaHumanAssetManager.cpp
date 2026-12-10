// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProjectUtilities/MetaHumanAssetManager.h"

#include "Import/MetaHumanAssetUpdateHandler.h"
#include "Import/MetaHumanImport.h"
#include "MetaHumanAssetReport.h"
#include "MetaHumanSDKEditor.h"
#include "ProjectUtilities/MetaHumanDependencyWalker.h"
#include "ProjectUtilities/MetaHumanProjectUtilities.h"
#include "Verification/MetaHumanCharacterTypesVerificationExtensionBase.h"
#include "Verification/MetaHumanCharacterVerification.h"

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Developer/FileUtilities/Public/FileUtilities/ZipArchiveReader.h"
#include "Developer/FileUtilities/Public/FileUtilities/ZipArchiveWriter.h"
#include "EditorAssetLibrary.h"
#include "Engine/Blueprint.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "EngineAnalytics.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "HAL/PlatformFileManager.h"
#include "JsonObjectConverter.h"
#include "K2Node_Variable.h"
#include "Materials/Material.h"
#include "Misc/FileHelper.h"

// Skeleton definitions extracted to avoid clutter
#include "MetaHumanSkeletonDefinitions.inl"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanAssetManager)

#define LOCTEXT_NAMESPACE "MetaHumanAssetManager"

namespace UE::MetaHuman::Private
{
FString GetFilename(const FString& PackageName)
{
	FString Filename;
	FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, FPackageName::GetAssetPackageExtension());
	return Filename;
}

FMetaHumanArchiveEntry WriteToArchive(const FString& Filename, const FString& RootPackagePath, FZipArchiveWriter& ArchiveWriter, FString Version, FString ArchiveSubFolder)
{
	TArray<uint8> Data;
	FFileHelper::LoadFileToArray(Data, *Filename);
	FString RelativeFilename = Filename;
	FPaths::MakePathRelativeTo(RelativeFilename, *RootPackagePath);
	ArchiveWriter.AddFile(ArchiveSubFolder / RelativeFilename, Data, FDateTime::Now());
	return {RelativeFilename, Version};
}

void WriteUAssetToArchive(const FString& Package, const FString& RootPackagePath, FZipArchiveWriter& ArchiveWriter, FMetaHumanArchiveContents& Contents, FString ArchiveSubFolder)
{
	FString Version = TEXT("0.0");
	FString MainAssetName = FPaths::GetPath(Package) / FString::Format(TEXT("{0}.{0}"), {FPaths::GetBaseFilename(Package)});
	if (const UObject* Asset = LoadObject<UObject>(nullptr, *MainAssetName))
	{
		if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(Asset))
		{
			if (const FString* VersionMetaData = Metadata->Find(TEXT("MHAssetVersion")))
			{
				Version = *VersionMetaData;
			}
		}
	}

	FString PackageFilename = GetFilename(Package);
	// Don't add files that don't exist. These will cause crashes.
	if (IFileManager::Get().FileExists(*PackageFilename))
	{
		Contents.Files.Add(WriteToArchive(PackageFilename, RootPackagePath, ArchiveWriter, Version, ArchiveSubFolder));
	}
}

// Writes a uasset to the archive at an explicit archive-relative path (for remapped external dependencies).
void WriteUAssetToArchiveAt(const FString& Package, const FString& ArchiveRelativePath, FZipArchiveWriter& ArchiveWriter, FMetaHumanArchiveContents& Contents, const FString& ArchiveSubFolder)
{
	FString Version = TEXT("0.0");
	FString MainAssetName = FPaths::GetPath(Package) / FString::Format(TEXT("{0}.{0}"), {FPaths::GetBaseFilename(Package)});
	if (const UObject* Asset = LoadObject<UObject>(nullptr, *MainAssetName))
	{
		if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(Asset))
		{
			if (const FString* VersionMetaData = Metadata->Find(TEXT("MHAssetVersion")))
			{
				Version = *VersionMetaData;
			}
		}
	}

	FString PackageFilename = GetFilename(Package);
	if (IFileManager::Get().FileExists(*PackageFilename))
	{
		TArray<uint8> Data;
		FFileHelper::LoadFileToArray(Data, *PackageFilename);
		ArchiveWriter.AddFile(ArchiveSubFolder / ArchiveRelativePath, Data, FDateTime::Now());
		Contents.Files.Add({ArchiveRelativePath, Version});
	}
}

template <typename T>
void AddJsonToArchive(const T& StructReference, FString Filename, FZipArchiveWriter& ArchiveWriter)
{
	FString JsonString;
	FJsonObjectConverter::CustomExportCallback EmbedVerificationReport = FJsonObjectConverter::CustomExportCallback::CreateLambda([](FProperty* Property, const void* Value) -> TSharedPtr<FJsonValue>
	{
		if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			if (ObjectProperty->GetName() == TEXT("VerificationReport"))
			{
				if (const UMetaHumanAssetReport* Report = Cast<UMetaHumanAssetReport>(ObjectProperty->GetObjectPropertyValue(Value)))
				{
					TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
					FJsonObjectConverter::UStructToJsonObject(UMetaHumanAssetReport::StaticClass(), Report, Out);
					return MakeShared<FJsonValueObject>(Out);
				}
			}
		}
		// Returning nullptr will fall-through to default serialisation handling
		return nullptr;
	});
	FJsonObjectConverter::UStructToJsonObjectString(StructReference, JsonString, 0, 0, 0, &EmbedVerificationReport);
	TStringConversion<TStringConvert<TCHAR, char>> Convert = StringCast<ANSICHAR>(*JsonString);
	const TConstArrayView<uint8> JsonView(reinterpret_cast<const uint8*>(Convert.Get()), Convert.Length());
	ArchiveWriter.AddFile(Filename, JsonView, FDateTime::Now());
}

void AddCompatibilityDetails(const FAssetData& AssetData, FMetaHumanAssetDescription& Asset)
{
	if (const UClass* AssetClass = AssetData.GetClass())
	{
		if (AssetClass->IsChildOf<UTexture>())
		{
			if (UTexture* Texture = Cast<UTexture>(AssetData.GetSoftObjectPath().TryLoad()))
			{
				// Ignore the default placeholder textures
				if (Texture->VirtualTextureStreaming && !AssetData.GetObjectPathString().Contains(TEXT("/Common/Lookdev_UHM/Common/Textures/Placeholders/")))
				{
					// Count all textures using VT
					Asset.Details.NumVirtualTextures += 1;
				}
			}
		}
		else if (AssetClass->IsChildOf<UMaterial>())
		{
			if (UMaterial* Material = Cast<UMaterial>(AssetData.GetSoftObjectPath().TryLoad()))
			{
				const UMaterialEditorOnlyData* EditorOnlyData = Material->GetEditorOnlyData();
				if (EditorOnlyData && EditorOnlyData->FrontMaterial.IsConnected())
				{
					// Count all materials that require substrate enabled
					Asset.Details.NumSubstrateMaterials += 1;
				}
			}
		}
	}
}

void AddGroomDetails(FMetaHumanAssetDescription& Asset)
{
	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	for (const FName& Package : Asset.DependentPackages)
	{
		TArray<FAssetData> PackagedAssets;
		AssetRegistry.GetAssetsByPackageName(Package, PackagedAssets);
		for (const FAssetData& AssetData : PackagedAssets)
		{
			AddCompatibilityDetails(AssetData, Asset);
			if (const UClass* AssetClass = AssetData.GetClass())
			{
				if (AssetClass->IsChildOf<UGroomBindingAsset>())
				{
					if (UGroomBindingAsset* GroomBindingAsset = Cast<UGroomBindingAsset>(AssetData.GetSoftObjectPath().TryLoad()))
					{
						if (UGroomAsset* GroomAsset = GroomBindingAsset->GetGroom())
						{
							Asset.Details.NumUniqueGrooms += 1;
							Asset.Details.StrandsCount += GroomAsset->GetHairDescription().GetNumStrands();
							Asset.Details.StrandsPointCount += GroomAsset->GetHairDescription().GetNumVertices();

							Asset.Details.bPhysics = GroomAsset->GetHairGroupsPhysics().Num() != 0;
							Asset.Details.bHasLods = GroomAsset->GetLODCount() != 1;

							for (const FHairGroupsCardsSourceDescription& Cards : GroomAsset->GetHairGroupsCards())
							{
								if (Cards.ImportedMesh)
								{
									Asset.Details.CardMeshCount += 1;
									if (Cards.ImportedMesh->GetNumLODs())
									{
										Asset.Details.CardMeshVertices += Cards.ImportedMesh->GetNumVertices(0);
									}
									for (const TObjectPtr<UTexture2D>& Texture : Cards.Textures.Textures)
									{
										if (Texture)
										{
											Asset.Details.CardMeshTextureResolution.X = TMathUtil<int32>::Max(Asset.Details.CardMeshTextureResolution.X, Texture->GetSizeX());
											Asset.Details.CardMeshTextureResolution.Y = TMathUtil<int32>::Max(Asset.Details.CardMeshTextureResolution.Y, Texture->GetSizeY());
										}
									}
								}
							}
							for (const FHairGroupsMeshesSourceDescription& Meshes : GroomAsset->GetHairGroupsMeshes())
							{
								if (Meshes.ImportedMesh)
								{
									Asset.Details.VolumeMeshCount += 1;
									if (Meshes.ImportedMesh->GetNumLODs())
									{
										Asset.Details.VolumeMeshVertices += Meshes.ImportedMesh->GetNumVertices(0);
									}
									for (const TObjectPtr<UTexture2D>& Texture : Meshes.Textures.Textures)
									{
										if (Texture)
										{
											Asset.Details.VolumeMeshTextureResolution.X = TMathUtil<int32>::Max(Asset.Details.VolumeMeshTextureResolution.X, Texture->GetSizeX());
											Asset.Details.VolumeMeshTextureResolution.Y = TMathUtil<int32>::Max(Asset.Details.VolumeMeshTextureResolution.Y, Texture->GetSizeY());
										}
									}
								}
							}
						}
					}
				}
				else if (AssetClass->IsChildOf<UMaterial>())
				{
					Asset.Details.NumMaterials += 1;
				}
			}
		}
	}
}

void AddClothingDetails(FMetaHumanAssetDescription& Asset)
{
	Asset.Details.NumUniqueClothingItems += 1;

	FClothingAssetDetails ClothingDetails = FMetaHumanCharacterVerification::Get().GetDetailsForClothingAsset(Asset.AssetData.GetAsset());
	Asset.Details.bResizesWithBlendableBodies = ClothingDetails.bResizesWithBlendableBodies;
	Asset.Details.bHasClothingMask = ClothingDetails.bHasClothingMask;

	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	for (const FName& Package : Asset.DependentPackages)
	{
		TArray<FAssetData> PackagedAssets;
		AssetRegistry.GetAssetsByPackageName(Package, PackagedAssets);
		for (const FAssetData& AssetData : PackagedAssets)
		{
			AddCompatibilityDetails(AssetData, Asset);
			if (const UClass* AssetClass = AssetData.GetClass())
			{
				if (AssetClass->IsChildOf<USkeletalMesh>())
				{
					if (USkeletalMesh* SkelMeshAsset = Cast<USkeletalMesh>(AssetData.GetSoftObjectPath().TryLoad()))
					{
						Asset.Details.IncludedLods = SkelMeshAsset->GetLODNum();
						if (Asset.Details.IncludedLods)
						{
							Asset.Details.Lod0VertCount = SkelMeshAsset->GetMeshDescription(0)->Vertices().Num();
						}
					}
				}
			}
		}
	}
}

void AddCharacterDetails(FMetaHumanAssetDescription& Asset)
{
	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	for (const FName& Package : Asset.DependentPackages)
	{
		TArray<FAssetData> PackagedAssets;
		AssetRegistry.GetAssetsByPackageName(Package, PackagedAssets);
		for (const FAssetData& AssetData : PackagedAssets)
		{
			AddCompatibilityDetails(AssetData, Asset);
			if (const UClass* AssetClass = AssetData.GetClass())
			{
				if (AssetClass->IsChildOf<UGroomBindingAsset>())
				{
					Asset.Details.bContainsGrooms = true;
				}
				else if (AssetClass->IsChildOf<USkeletalMesh>())
				{
					if (!AssetData.GetFullName().EndsWith("_FaceMesh") && !AssetData.GetFullName().EndsWith("_body"))
					{
						Asset.Details.bContainsClothing = true;
					}
				}
				else if (FMetaHumanCharacterVerification::Get().IsOutfitAsset(AssetData.GetAsset()))
				{
					Asset.Details.bContainsClothing = true;
				}
				if (AssetClass->IsChildOf<UBlueprint>())
				{
					static const FName MetaHumanAssetQualityLevelKey = TEXT("MHExportQuality");
					if (const UObject* BluePrint = AssetData.GetSoftObjectPath().TryLoad())
					{
						if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(BluePrint))
						{
							if (const FString* AssetQualityMetaData = Metadata->Find(MetaHumanAssetQualityLevelKey))
							{
								const int64 ParsedValue = StaticEnum<EMetaHumanQualityLevel>()->GetValueByName(FName(*AssetQualityMetaData));
								if (ParsedValue != INDEX_NONE)
								{
									Asset.Details.PlatformsIncluded.Add(static_cast<EMetaHumanQualityLevel>(ParsedValue));
								}
							}
						}
					}
				}
			}
		}
	}

	// Is this an editable character or an assembly?
	Asset.Details.bIsEditableCharacter = FMetaHumanCharacterVerification::Get().IsCharacterAsset(Asset.AssetData.GetAsset());

	if (Asset.Details.PlatformsIncluded.IsEmpty() && !Asset.Details.bIsEditableCharacter)
	{
		// If there is no information in the scene assume there is one cinematic character
		Asset.Details.PlatformsIncluded.Add(EMetaHumanQualityLevel::Cinematic);
	}

	// We only support single characters for now.
	Asset.Details.NumUniqueCharacters = 1;
}

bool IsSkeletonCompatible(const USkeleton* ToTest, const TMap<FName, FName>& TestHierarchy)
{
	FReferenceSkeleton ReferenceSkeleton = ToTest->GetReferenceSkeleton();
	int FoundMHBones = 0;
	for (int BoneIndex = 1; BoneIndex < ReferenceSkeleton.GetNum(); BoneIndex++)
	{
		FName BoneName = ReferenceSkeleton.GetBoneName(BoneIndex);
		// If the skeleton has a bone from the MH hierarchy, then the nearest ancestor also from the MH hierarchy
		// must be its direct parent in the MH hierarchy. This allows for bones to be added and the tree to be pruned
		// but not for the tree to be re-ordered or for bits of the hierarchy to be removed from the middle.
		if (TestHierarchy.Contains(BoneName))
		{
			FoundMHBones += 1;
			bool FoundParent = false;
			FName ExpectedParent = TestHierarchy[ReferenceSkeleton.GetBoneName(BoneIndex)];
			int ParentIndex = BoneIndex;
			do
			{
				if (ParentIndex == 0)
				{
					// Got all the way to the top looking for the parent.
					return false;
				}
				ParentIndex = ReferenceSkeleton.GetParentIndex(ParentIndex);
				FName ParentBone = ReferenceSkeleton.GetBoneName(ParentIndex);
				if (ExpectedParent == ParentBone)
				{
					FoundParent = true;
				}
				else if (TestHierarchy.Contains(ParentBone))
				{
					// Found another MH bone before we found the parent
					return false;
				}
			}
			while (!FoundParent);
		}
	}

	// This is totally arbitrary - we want it to match more than none, but we don't need it to match the entire skeleton
	// If we require the new skeleton to be a strict super-set of the MH base skeleton then we can set this to be the
	// number of bones in TestHierarchy
	static constexpr int RequiredMHBoneMatches = 4;
	return FoundMHBones > RequiredMHBoneMatches;
}
}

FMetaHumanAssetDescription::FMetaHumanAssetDescription(const FAssetData& InAssetData, EMetaHumanAssetType InAssetType, const FName& DisplayName) :
	Name(DisplayName.IsNone() ? InAssetData.AssetName : DisplayName),
	AssetData(InAssetData),
	AssetType(InAssetType)
{
	UMetaHumanAssetManager::UpdateAssetDependencies(*this);
}

bool UMetaHumanAssetManager::CreateArchive(const TArray<FMetaHumanAssetDescription>& Assets, const FString& ArchivePath)
{
	using namespace UE::MetaHuman;

	// TODO - these zips are uncompressed, use Jarl's zlib support.
	IFileHandle* ArchiveFile = FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*ArchivePath);
	if (!ArchiveFile)
	{
		return false;
	}

	// FZipArchiveWriter closes and deletes ArchiveFile in the destructor
	FZipArchiveWriter ArchiveWriter(ArchiveFile);

	bool bMultiAssetArchive = Assets.Num() > 1;
	bool bFirstAsset = true;
	FMetaHumanMultiArchiveDescription ArchiveDescription;

	for (const FMetaHumanAssetDescription& Asset : Assets)
	{
		FMetaHumanArchiveContents Contents;
		FString ArchiveSubFolder = bMultiAssetArchive ? Asset.Name.ToString() : TEXT("");
		ArchiveDescription.ContainedArchives.Add(ArchiveSubFolder);
		const FString RootPackage = Asset.AssetData.PackageName.ToString();
		FString RootPackagePath = Private::GetFilename(RootPackage);

		if (Asset.AssetType == EMetaHumanAssetType::CharacterAssembly)
		{
			// If we are a MetaHuman we need to go up another folder to get the proper root path.
			RootPackagePath = FPaths::GetPath(RootPackagePath);
		}

		FString RootPackageFolder = FPaths::GetPath(RootPackagePath);

		// Determine the package-space root path for detecting external dependencies.
		FString RootPackageName = Asset.AssetData.PackagePath.ToString();
		if (Asset.AssetType == EMetaHumanAssetType::CharacterAssembly)
		{
			RootPackageName = FPaths::GetPath(RootPackageName);
		}

		// We need a mutable copy of the asset to record redirects into the manifest.
		FMetaHumanAssetDescription MutableAsset = Asset;

		for (const FName& Dependency : Asset.DependentPackages)
		{
			const FString DependencyStr = Dependency.ToString();
			if (FPaths::IsUnderDirectory(DependencyStr, RootPackageName))
			{
				// Internal dependency — write at its normal relative path.
				Private::WriteUAssetToArchive(DependencyStr, RootPackagePath, ArchiveWriter, Contents, ArchiveSubFolder);
			}
			else
			{
				// External dependency — remap into the archive under the asset's name folder.
				// e.g. /Game/Outfits/CaptainOutfit/OA_Captain -> TestCharacter/Outfits/CaptainOutfit/OA_Captain.uasset
				FString ExternalRelativePath = DependencyStr;
				ExternalRelativePath.RemoveFromStart(TEXT("/Game/"));
				const FString ArchiveRelativePath = Asset.Name.ToString() / ExternalRelativePath + FPackageName::GetAssetPackageExtension();

				Private::WriteUAssetToArchiveAt(DependencyStr, ArchiveRelativePath, ArchiveWriter, Contents, ArchiveSubFolder);

				// Record redirect: archive-relative package path -> original source path.
				// On import, this tells the importer to register a redirect from the original
				// path so that existing references in other assets resolve to the imported copy.
				const FString ArchiveRelativePackage = Asset.Name.ToString() / ExternalRelativePath;
				MutableAsset.PackageRedirects.Add(ArchiveRelativePackage, DependencyStr);
			}
		}

		// Add in optional extra MetaHuman data files
		if (Asset.AssetType == EMetaHumanAssetType::CharacterAssembly)
		{
			const FString VersionFile = RootPackageFolder / Asset.Name.ToString() / TEXT("VersionInfo.txt");
			if (IFileManager::Get().FileExists(*VersionFile))
			{
				Contents.Files.Add(Private::WriteToArchive(VersionFile, RootPackagePath, ArchiveWriter, TEXT("0.0"), ArchiveSubFolder));
			}
			const FString DnaFile = RootPackageFolder / Asset.Name.ToString() / TEXT("SourceAssets") / Asset.Name.ToString() + TEXT(".dna");
			if (IFileManager::Get().FileExists(*DnaFile))
			{
				Contents.Files.Add(Private::WriteToArchive(DnaFile, RootPackagePath, ArchiveWriter, TEXT("0.0"), ArchiveSubFolder));
			}
			const FString CommonVersionFile = RootPackageFolder / TEXT("Common") / TEXT("VersionInfo.txt");
			if (IFileManager::Get().FileExists(*CommonVersionFile))
			{
				Contents.Files.Add(Private::WriteToArchive(CommonVersionFile, RootPackagePath, ArchiveWriter, TEXT("0.0"), ArchiveSubFolder));
			}
		}
		Private::AddJsonToArchive(MutableAsset, ArchiveSubFolder / TEXT("Manifest.json"), ArchiveWriter);
		Private::AddJsonToArchive(Contents, ArchiveSubFolder / TEXT("FileList.json"), ArchiveWriter);
		if (bMultiAssetArchive && bFirstAsset)
		{
			Private::AddJsonToArchive(MutableAsset, TEXT("Manifest.json"), ArchiveWriter);
		}

		if (bFirstAsset)
		{
			AnalyticsEvent(TEXT("ArchiveCreated"), {
								{TEXT("AssetType"), UEnum::GetDisplayValueAsText(Asset.AssetType).ToString()},
								{TEXT("NumAssets"), Assets.Num()}
							});
		}
		bFirstAsset = false;
	}

	if (bMultiAssetArchive)
	{
		Private::AddJsonToArchive(ArchiveDescription, TEXT("ArchiveContents.json"), ArchiveWriter);
	}

	return true;
}

FMetaHumanAssetDescription& UMetaHumanAssetManager::UpdateAssetDependencies(FMetaHumanAssetDescription& Asset)
{
	using namespace UE::MetaHuman::DependencyWalker;

	// Find all dependent packages
	Asset.DependentPackages.Reset();

	// Build the seed list separately from DependentPackages so the visitor can grow
	// DependentPackages freely without aliasing the walker's seed view.
	TArray<FName> Seeds;
	Seeds.Add(Asset.AssetData.PackageName);
	Asset.DependentPackages.Add(Asset.AssetData.PackageName);

	// Add in optional WardrobeItem files as dependency roots
	if (Asset.AssetType == EMetaHumanAssetType::OutfitClothing || Asset.AssetType == EMetaHumanAssetType::SkeletalClothing || Asset.AssetType == EMetaHumanAssetType::Groom)
	{
		const FName WardrobeItem = GetWardrobeItemPackage(Asset.AssetData.PackageName);
		if (!WardrobeItem.IsNone())
		{
			Seeds.Add(WardrobeItem);
			Asset.DependentPackages.Add(WardrobeItem);
		}
	}

	FString RootPath = Asset.AssetData.PackagePath.ToString();
	if (Asset.AssetType == EMetaHumanAssetType::CharacterAssembly)
	{
		// CharacterAssembly goes one level up to include Common/ sibling folder.
		RootPath = FPaths::GetPath(RootPath);
	}
	else
	{
		// Non-assembly types can reference dependencies anywhere under /Game/.
		RootPath = TEXT("/Game");
	}

	WalkDependencies(Seeds, [&Asset, &RootPath](const FName& /*Source*/, const FName& Dependency) -> EVisitResult
	{
		// Skip excluded sub-asset roots and their entire dependency subtrees.
		if (Asset.ExcludedSubAssetRoots.Contains(Dependency))
		{
			return EVisitResult::Skip;
		}
		// Exclude dependencies outside the allowed root. For CharacterAssembly this is
		// the parent folder (to include Common/); for other types it is /Game/.
		if (!FPaths::IsUnderDirectory(Dependency.ToString(), RootPath))
		{
			return EVisitResult::Skip;
		}
		Asset.DependentPackages.Add(Dependency);
		return EVisitResult::Follow;
	});

	return Asset;
}

FMetaHumanAssetDescription& UMetaHumanAssetManager::UpdateAssetDetails(FMetaHumanAssetDescription& Asset)
{
	using namespace UE::MetaHuman::Private;

	// Gather generic data
	Asset.TotalSize = 0;

	for (const FName& Package : Asset.DependentPackages)
	{
		FString FileName = FPackageName::LongPackageNameToFilename(Package.ToString(), FPackageName::GetAssetPackageExtension());
		Asset.TotalSize += IFileManager::Get().FileSize(*FileName);
	}

	// Gather type-specific details
	Asset.Details = {};
	if (Asset.AssetType == EMetaHumanAssetType::Groom)
	{
		AddGroomDetails(Asset);
	}

	if (Asset.AssetType == EMetaHumanAssetType::SkeletalClothing || Asset.AssetType == EMetaHumanAssetType::OutfitClothing)
	{
		AddClothingDetails(Asset);
	}

	if (Asset.AssetType == EMetaHumanAssetType::CharacterAssembly || Asset.AssetType == EMetaHumanAssetType::Character)
	{
		AddCharacterDetails(Asset);
	}

	Asset.Details.EngineVersion = FEngineVersion::Current().ToString(EVersionComponent::Minor);

	return Asset;
}

FString UMetaHumanAssetManager::GetPackagingFolderForAssetType(const EMetaHumanAssetType AssetType)
{
	return FString();
}

FTopLevelAssetPath UMetaHumanAssetManager::GetMainAssetClassPathForAssetType(const EMetaHumanAssetType AssetType)
{
	if (AssetType == EMetaHumanAssetType::Groom)
	{
		return UGroomBindingAsset::StaticClass()->GetClassPathName();
	}
	if (AssetType == EMetaHumanAssetType::SkeletalClothing)
	{
		return USkeletalMesh::StaticClass()->GetClassPathName();
	}
	if (AssetType == EMetaHumanAssetType::OutfitClothing)
	{
		// Use a string to avoid bringing in a plugin dependency just to check a class type
		return FTopLevelAssetPath(FName("/Script/ChaosOutfitAssetEngine"), FName("ChaosOutfitAsset")); // UChaosOutfitAsset::StaticClass()->GetClassPathName();
	}
	if (AssetType == EMetaHumanAssetType::Character)
	{
		// Use a string to avoid bringing in a plugin dependency just to check a class type
		return FTopLevelAssetPath(FName("/Script/MetaHumanCharacter"), FName("MetaHumanCharacter")); // UMetaHumanCharacter::StaticClass()->GetClassPathName();
	}
	return UBlueprint::StaticClass()->GetClassPathName();
}

FName UMetaHumanAssetManager::GetWardrobeItemPackage(FName MainAssetPackage)
{
	using namespace UE::MetaHuman::Private;

	FString RootPackageFolder = FPaths::GetPath(GetFilename(MainAssetPackage.ToString()));
	TArray<FString> WardrobeItemFiles;
	IFileManager::Get().FindFiles(WardrobeItemFiles, *RootPackageFolder, TEXT("WI_*.*"));
	if (WardrobeItemFiles.Num())
	{
		FString WardrobeItemPackageName;
		// Take the first "WI_" file if present.
		if (FPackageName::TryConvertFilenameToLongPackageName(RootPackageFolder / WardrobeItemFiles[0], WardrobeItemPackageName))
		{
			return FName(WardrobeItemPackageName);
		}
	}
	return FName();
}

TArray<FMetaHumanAssetDescription> UMetaHumanAssetManager::FindAssetsForPackaging(EMetaHumanAssetType AssetType)
{
	using namespace UE::MetaHuman;

	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	TArray<FMetaHumanAssetDescription> FoundAssets;

	if (AssetType == EMetaHumanAssetType::CharacterAssembly)
	{
		// Find CharacterAssembly assets: query for UBlueprint assets under /Game/ that follow
		// the MetaHuman naming convention (BP_<Name>).
		FARFilter Filter;
		Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
		Filter.PackagePaths.Add(FName(TEXT("/Game")));
		Filter.bRecursivePaths = true;

		TArray<FAssetData> AllBlueprints;
		AssetRegistry.GetAssets(Filter, AllBlueprints);
		for (const FAssetData& AssetData : AllBlueprints)
		{
			const FString AssetName = AssetData.AssetName.ToString();
			if (!AssetName.StartsWith(TEXT("BP_")))
			{
				continue;
			}

			// Verify this is a MetaHuman by checking for the correct folder structure.
			const FString CharacterName = AssetName.Mid(3); // Strip "BP_" prefix
			const FString FolderName = FPaths::GetBaseFilename(AssetData.PackagePath.ToString());
			const FString RootPath = FPaths::GetPath(AssetData.PackagePath.ToString());
			if (FolderName != CharacterName || !AssetRegistry.PathExists(RootPath / TEXT("Common")))
			{
				continue;
			}

			FoundAssets.Emplace(AssetData, EMetaHumanAssetType::CharacterAssembly, FName(CharacterName));
		}
	}
	else
	{
		// For non-assembly types, find all assets of the matching class under /Game/.
		FARFilter Filter;
		Filter.ClassPaths.Add(GetMainAssetClassPathForAssetType(AssetType));
		Filter.PackagePaths.Add(FName(TEXT("/Game")));
		Filter.bRecursivePaths = true;

		TArray<FAssetData> PotentialAssets;
		AssetRegistry.GetAssets(Filter, PotentialAssets);
		for (const FAssetData& AssetData : PotentialAssets)
		{
			FoundAssets.Emplace(AssetData, AssetType);
		}
	}

	return FoundAssets;
}

bool UMetaHumanAssetManager::IsAssetOfType(const FName& RootPackage, EMetaHumanAssetType AssetType)
{
	// Ensure the asset is the correct type.
	TArray<FAssetData> PackageAssets;
	IAssetRegistry::GetChecked().GetAssetsByPackageName(RootPackage, PackageAssets);
	if (PackageAssets.IsEmpty() || PackageAssets[0].AssetClassPath != GetMainAssetClassPathForAssetType(AssetType))
	{
		return false;
	}

	return true;
}

bool UMetaHumanAssetManager::IsMetaHumanBodyCompatibleSkeleton(const USkeleton* ToTest)
{
	using namespace UE::MetaHuman;
	return Private::IsSkeletonCompatible(ToTest, MetaHumanBodyHierarchy);
}

bool UMetaHumanAssetManager::IsMetaHumanFaceCompatibleSkeleton(const USkeleton* ToTest)
{
	using namespace UE::MetaHuman;
	return Private::IsSkeletonCompatible(ToTest, MetaHumanFacialHierarchy);
}

TFuture<bool> UMetaHumanAssetManager::ImportArchive(const FString& ArchivePath, const FMetaHumanImportOptions& ImportOptions, UMetaHumanAssetReport* Report)
{
	using namespace UE::MetaHuman;

	// Read the manifest from the archive
	IFileHandle* ArchiveFile = FPlatformFileManager::Get().GetPlatformFile().OpenRead(*ArchivePath);
	TSharedPtr<FZipArchiveReader> ZipReader = MakeShared<FZipArchiveReader>(ArchiveFile);
	TArray<uint8> FileContents;
	ZipReader->TryReadFile(TEXT("Manifest.json"), FileContents);
	FString ReadData(FileContents.Num(), reinterpret_cast<ANSICHAR*>(FileContents.GetData()));

	Report->SetVerbose(ImportOptions.bVerbose);

	FMetaHumanAssetDescription SourceDescription;
	FJsonObjectConverter::JsonObjectStringToUStruct(ReadData, &SourceDescription);

	if (SourceDescription.AssetType == EMetaHumanAssetType::CharacterAssembly)
	{
		FString SourcePath = FPaths::GetPath(FPaths::GetPath(SourceDescription.DependentPackages[0].ToString()));
		FMetaHumanImportDescription ImportParams{
			SourceDescription.Name.ToString(),
			TEXT("Common"),
			SourceDescription.Name.ToString(),
			"",
			false,
			SourcePath,
			FMetaHumanImportDescription::DefaultDestinationPath,
			{},
			ImportOptions.bForceUpdate,
			false,
			ZipReader,
			Report,
			SourceDescription.PackageRedirects
		};
		return FMetaHumanAssetUpdateHandler::Enqueue(ImportParams);
	}

	//TODO: Grooms and clothing

	// Failure to handle package import
	TPromise<bool> ImportResultPromise;
	TFuture<bool> ImportResultFuture = ImportResultPromise.GetFuture();
	Report->AddError({LOCTEXT("UnsupportedImportOperation", "An attempt was made to import an unsupported archive type")});
	ImportResultPromise.SetValue(false);

	return ImportResultFuture;
}

TArray<FMetaHumanExcludableSubAsset> UMetaHumanAssetManager::FindExcludableSubAssets(const FMetaHumanAssetDescription& Asset)
{
	TArray<FMetaHumanExcludableSubAsset> ExcludableSubAssets;

	// Only CharacterAssembly and Character types have meaningful sub-assets to exclude.
	if (Asset.AssetType != EMetaHumanAssetType::CharacterAssembly && Asset.AssetType != EMetaHumanAssetType::Character)
	{
		return ExcludableSubAssets;
	}

	// Find WardrobeItem packages (WI_*) in the dependency tree.
	// These represent discrete sub-assets (Grooms, Clothing) that can be individually excluded.
	const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	for (const FName& Package : Asset.DependentPackages)
	{
		const FString PackageLeaf = FPackageName::GetShortName(Package);
		if (!PackageLeaf.StartsWith(TEXT("WI_")))
		{
			continue;
		}

		// Determine the sub-asset type from the WardrobeItem's dependencies.
		EMetaHumanAssetType SubAssetType = EMetaHumanAssetType::None;
		FName DisplayName = Package;
		TArray<FName> WIDeps;
		AssetRegistry.GetDependencies(Package, WIDeps);
		for (const FName& WIDep : WIDeps)
		{
			TArray<FAssetData> DepAssets;
			AssetRegistry.GetAssetsByPackageName(WIDep, DepAssets);
			for (const FAssetData& DepAsset : DepAssets)
			{
				if (DepAsset.AssetClassPath == GetMainAssetClassPathForAssetType(EMetaHumanAssetType::Groom))
				{
					SubAssetType = EMetaHumanAssetType::Groom;
					DisplayName = DepAsset.AssetName;
				}
				else if (DepAsset.AssetClassPath == GetMainAssetClassPathForAssetType(EMetaHumanAssetType::SkeletalClothing))
				{
					SubAssetType = EMetaHumanAssetType::SkeletalClothing;
					DisplayName = DepAsset.AssetName;
				}
				else if (DepAsset.AssetClassPath == GetMainAssetClassPathForAssetType(EMetaHumanAssetType::OutfitClothing))
				{
					SubAssetType = EMetaHumanAssetType::OutfitClothing;
					DisplayName = DepAsset.AssetName;
				}
			}
		}

		FMetaHumanExcludableSubAsset SubAsset;
		SubAsset.Name = DisplayName;
		SubAsset.AssetType = SubAssetType;
		SubAsset.RootPackage = Package;
		SubAsset.bIncluded = !Asset.ExcludedSubAssetRoots.Contains(Package);
		ExcludableSubAssets.Add(MoveTemp(SubAsset));
	}

	return ExcludableSubAssets;
}
#undef LOCTEXT_NAMESPACE
