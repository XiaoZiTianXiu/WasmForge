// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlMetadata.h"
#include "ISourceControlModule.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlTasks.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Modules/ModuleManager.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/PackageFileSummary.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Subsystems/BrowseToAssetOverrideSubsystem.h"
#include "GameFramework/Actor.h"
#include "Misc/AssetRegistryInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Algo/AllOf.h"
#include "Algo/Transform.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "ActorFolderDesc.h"
#include "ActorFolder.h"
#include "AssetThumbnail.h"
#include "AssetCompilingManager.h"
#include "ContentStreaming.h"
#include "Engine/Texture.h"
#include "ObjectTools.h"
#include "ImageUtils.h"

namespace LoreSourceControlMetadata
{

static bool gMetadataEnableThumbnailExtraction = true;
static TAutoConsoleVariable<bool> CVarLoreRevisionControlMetadataEnableThumbnailExtraction(
	TEXT("LoreSourceControl.Metadata.EnableThumbnailExtraction"),
	gMetadataEnableThumbnailExtraction,
	TEXT("Enables extracting the stored thumbnail when extracting metadata."));

static bool gMetadataEnableThumbnailGeneration = true;
static TAutoConsoleVariable<bool> CVarLoreRevisionControlMetadataEnableThumbnailGeneration(
	TEXT("LoreSourceControl.Metadata.EnableThumbnailGeneration"),
	gMetadataEnableThumbnailGeneration,
	TEXT("Enables generating a thumbnail when extracting metadata."));

// Carries the work of metadata extraction that is split in two phases.
// - Phase 1 extract the metadata/thumbnail on the game thread.
// - Phase 2 writes the extracted metadata/thumbnail to disk on any worker thread.
struct FExtractMetadataPayload
{
	// Inputs
	FString PackagePath;
	FString MetadataPath;     // empty => skip metadata write
	FString ThumbnailPath;    // empty => skip thumbnail write

	// Phase-1 results
	bool                  bHasMetadata = false;
	FString               AssetName;
	FString               AssetClass;
	FString               AssetClassName;
	FString               AssetClassColor;
	TMap<FName, FString>  Tags;

	bool                  bHasThumbnail = false;
	FObjectThumbnail      Thumbnail;

	// Phase-2 results
	bool    bWroteMetadata  = false;
	bool    bWroteThumbnail = false;
	FString WrittenMetadataPath;
	FString WrittenThumbnailPath;
};

// Taken from: ValkyrieEditorAssetThumbnails.cpp
static FStringView GetClassNameFromGeneratedClassName(const FStringView& InGeneratedClassName)
{
	static TMap<FString, FString> FromGeneratedClass =
	{
		{TEXT("/Script/Engine.BlueprintGeneratedClass"), TEXT("/Script/Engine.Blueprint")},
		{TEXT("/Script/Engine.AnimBlueprintGeneratedClass"), TEXT("/Script/Engine.AnimBlueprint")},
		{TEXT("/Script/ControlRig.ControlRigBlueprintGeneratedClass"), TEXT("/Script/ControlRigDeveloper.ControlRigBlueprint")},
		{TEXT("/Script/UMG.WidgetBlueprintGeneratedClass"), TEXT("/Script/UMGEditor.WidgetBlueprint")}
	};

	const FString* Found = FromGeneratedClass.FindByHash(GetTypeHash(InGeneratedClassName), InGeneratedClassName);
	return Found ? FStringView(*Found) : FStringView();
}

// Waits for resources to stop compiling for a given object.
static void FlushNarrow(UObject* Object)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::FlushNarrow);

	FAssetCompilingManager::Get().FinishCompilationForObjects(MakeArrayView(&Object, 1));
}

// Waits for resources to become ready to render in a more elaborate way.
static void FlushWide()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::FlushWide);

	FlushAsyncLoading();
	FAssetCompilingManager::Get().FinishAllCompilation();
	UTexture::ForceUpdateTextureStreaming();
	IStreamingManager::Get().StreamAllResources();
}

// Returns true if every pixel in the thumbnail is the same color (e.g. fully black, fully grey).
// Such thumbnails are visually meaningless even though FObjectThumbnail::IsEmpty() considers them valid.
static bool IsThumbnailUniformColor(const FObjectThumbnail& InThumbnail)
{
	const TArray<uint8>& Bytes = InThumbnail.GetUncompressedImageData();
	const int32 NumPixels = Bytes.Num() / sizeof(FColor);
	if (NumPixels == 0)
	{
		return true;
	}

	const FColor* Colors = reinterpret_cast<const FColor*>(Bytes.GetData());
	const FColor FirstColor = Colors[0];
	for (int32 i = 1; i < NumPixels; i++)
	{
		if (Colors[i] != FirstColor)
		{
			return false;
		}
	}

	return true;
}

// Tags are somewhat odd. If the asset is loaded, it's expected that the Tags are gathered dynamically
// through the UObject::GetAssetRegistryTags function. If it's not loaded, the TagsAndValues member
// on the FAssetData contains the latest serialized data, which appears to get pruned once the UObject
// is loaded.
static bool ExtractTags(IAssetRegistry& InAssetRegistry, const FString& InPackagePath, const FAssetData& InAssetData, TMap<FName, FString>& OutTags)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::ExtractTags);

	auto IsValid = [](const TTuple<FName, FString>& InTuple)
	{
		static FName NAME_FiBData(TEXT("FiBData"));
		static FName NAME_ClassFlags(TEXT("ClassFlags"));
		static FName NAME_AssetImportData(TEXT("AssetImportData"));

		return InTuple.Key != NAME_FiBData
			&& InTuple.Key != NAME_ClassFlags
			&& InTuple.Key != NAME_AssetImportData;
	};

	if (InAssetData.IsAssetLoaded())
	{
		if (UObject* Asset = InAssetData.GetAsset())
		{
			// UWorld::GetAssetRegistryTags broadcasts and one of the registered delegates asserts on
			// a game thread requirement in FActorIteratorState.
			static FName NAME_World("World");
			if (Asset->GetClass()->GetFName() != NAME_World)
			{
				FAssetRegistryTagsContextData TagsContext(Asset, EAssetRegistryTagsCaller::Uncategorized);
				Asset->GetAssetRegistryTags(TagsContext);

				for (const TPair<FName, UObject::FAssetRegistryTag>& TagPair : TagsContext.Tags)
				{
					if (IsValid(MakeTuple(TagPair.Key, TagPair.Value.Value)))
					{
						OutTags.Add(TagPair.Key, TagPair.Value.Value);
					}
				}
			}
		}
	}
	else
	{
		Algo::TransformIf(InAssetData.TagsAndValues.CopyMap(), OutTags, IsValid, [](const TTuple<FName, FString>& InTuple) { return InTuple; });
	}

	return true;
}

static bool ExtractThumbnail(IAssetRegistry& InAssetRegistry, const FString& InPackagePath, const FAssetData& InAssetData, FObjectThumbnail& OutThumbnail)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::ExtractThumbnail);

	TArray<FName> ObjectFullNames;

	const FString ObjectFullName = InAssetData.GetFullName();
	const FName   ObjectFullNameFName(*ObjectFullName);
	ObjectFullNames.Add(ObjectFullNameFName);

	// Taken from: ValkyrieEditorAssetThumbnails.cpp
	if (ObjectFullName.EndsWith(TEXT("_C")))
	{
		FStringView ClassName;
		FStringView PackageName;
		FStringView ObjectName;
		FStringView SubObjectName;
		FPackageName::SplitFullObjectPath(ObjectFullName, ClassName, PackageName, ObjectName, SubObjectName);

		if (!ClassName.IsEmpty())
		{
			const FStringView FallbackClassName = GetClassNameFromGeneratedClassName(ClassName);
			if (!FallbackClassName.IsEmpty())
			{
				FNameBuilder FallbackNameBuilder;
				FallbackNameBuilder.Append(FallbackClassName);
				FallbackNameBuilder.AppendChar(TEXT(' '));
				FallbackNameBuilder.Append(ObjectFullName.RightChop(ClassName.Len() + 1).LeftChop(2));
				
				const FName ThumbnailName = FName(FallbackNameBuilder.ToView());
				ObjectFullNames.Add(ThumbnailName);
			}
		}
	}

	FThumbnailMap LoadedThumbnails;
	if (ThumbnailTools::ConditionallyLoadThumbnailsForObjects(ObjectFullNames, LoadedThumbnails))
	{
		for (const FName& Name : ObjectFullNames)
		{
			const FObjectThumbnail* LoadedThumbnail = LoadedThumbnails.Find(Name);
			if (LoadedThumbnail != nullptr && !LoadedThumbnail->IsEmpty() && !IsThumbnailUniformColor(*LoadedThumbnail))
			{
				OutThumbnail = *LoadedThumbnail;
				return true;
			}
		}
	}

	return false;
}

static bool GenerateThumbnail(IAssetRegistry& InAssetRegistry, const FString& InPackagePath, const FAssetData& InAssetData, FObjectThumbnail& OutThumbnail)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::GenerateThumbnail);

	if (UObject* Object = InAssetData.GetAsset())
	{
		FlushNarrow(Object);

		const FObjectThumbnail* GeneratedThumbnail = ThumbnailTools::GenerateThumbnailForObjectToSaveToDisk(Object);

		if (GeneratedThumbnail != nullptr && IsThumbnailUniformColor(*GeneratedThumbnail))
		{
			FlushWide();
			GeneratedThumbnail = ThumbnailTools::GenerateThumbnailForObjectToSaveToDisk(Object);
		}

		if (GeneratedThumbnail != nullptr && !GeneratedThumbnail->IsEmpty() && !IsThumbnailUniformColor(*GeneratedThumbnail))
		{
			OutThumbnail = *GeneratedThumbnail;
			return true;
		}
	}

	return false;
}

// Returns the pretty name of the asset ('Desk').
static FString GetAssetName(const FString& InPackagePath, const FAssetData& InAssetData)
{
	static const FName NAME_ActorLabel(TEXT("ActorLabel"));

	if (InAssetData.FindTag(NAME_ActorLabel))
	{
		FString ResultAssetName = TEXT("");
		InAssetData.GetTagValue(NAME_ActorLabel, ResultAssetName);

		return ResultAssetName;
	}
	else if (InAssetData.AssetClassPath == UActorFolder::StaticClass()->GetClassPathName())
	{
		FString ActorFolderPath = UActorFolder::GetAssetRegistryInfoFromPackage(InAssetData.PackageName).GetDisplayName();
		if (!ActorFolderPath.IsEmpty())
		{
			return ActorFolderPath;
		}
	}

	return InAssetData.AssetName.ToString();
}

// Returns the pretty (localized) name of the asset class ('Static Mesh').
static FString GetAssetClassName(const FString& InPackagePath, const FAssetData& InAssetData)
{
	FString Class = InAssetData.AssetClassPath.ToString();

	const TSharedPtr<IAssetTypeActions> AssetTypeActions = IAssetTools::Get().GetAssetTypeActionsForClass(InAssetData.GetClass()).Pin();
	if (AssetTypeActions.IsValid())
	{
		Class = AssetTypeActions->GetName().ToString();
	}

	return Class;
}

// Returns the RGB color (no alpha) as hex '#RRGGBB'.
static FString GetAssetClassColor(const FString& InPackagePath, const FAssetData& InAssetData)
{
	FColor Color = FColor::White;

	const TSharedPtr<IAssetTypeActions> AssetTypeActions = IAssetTools::Get().GetAssetTypeActionsForClass(InAssetData.GetClass()).Pin();
	if (AssetTypeActions.IsValid())
	{
		Color = AssetTypeActions->GetTypeColor();
	}

	return FString::Printf(TEXT("#%s"), *Color.ToHex().LeftChop(2));
}

// Returns the engine version the asset was saved with as MAJOR.MINOR or an empty string if that information is not present.
static FString GetAssetEngineVersion(const FString& InPackagePath, const FAssetData& InAssetData)
{
	// Create a file reader to load the file
	TUniquePtr<FArchive> FileReader(IFileManager::Get().CreateFileReader(*InPackagePath));
	if (FileReader != nullptr)
	{
		FPackageFileSummary FileSummary;
		(*FileReader) << FileSummary;

		// Make sure this is indeed a package
		if (FileSummary.Tag == PACKAGE_FILE_TAG)
		{
			if (!FileSummary.SavedByEngineVersion.IsEmpty())
			{
				return FileSummary.SavedByEngineVersion.ToString(EVersionComponent::Minor);
			}
		}
	}
	
	return FString();
}

static bool WriteThumbnailToDisk(const FAssetData& InAssetData, const FString& InPackagePath, const FString& InThumbnailPath, const FObjectThumbnail& InObjectThumbnail, int32 InSize = 256)
{
	const FString ThumbnailDirectory = FPaths::GetPath(InThumbnailPath);

	int32 Width = InObjectThumbnail.GetImageWidth();
	int32 Height = InObjectThumbnail.GetImageHeight();
	if (Width == 0 || Height == 0)
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Warning, "WriteThumbnailToDisk failed because dimensions are invalid for %ls.", *InThumbnailPath);
#endif
		return false;
	}

	// Grab the - uncompressed - bytes
	const TArray<uint8>& Bytes = InObjectThumbnail.GetUncompressedImageData();
	if (Bytes.Num() == 0)
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Warning, "WriteThumbnailToDisk failed because it failed to uncompress the data for %ls.", *InThumbnailPath);
#endif
		return false;
	}

	// Convert the bytes to colors
	TArray<FColor> Colors;
	Colors.SetNumUninitialized(Bytes.Num() / sizeof(FColor));
	FMemory::Memcpy(Colors.GetData(), Bytes.GetData(), Bytes.Num());

	// Resize if needed
	if (Width != InSize || Height != InSize)
	{
		TArray<FColor> ResizedColors;
		ResizedColors.SetNum(InSize * InSize);

		const bool bLinearSpace = true;
		const bool bForceOpaqueOutput = false;
		FImageUtils::ImageResize(Width, Height, Colors, InSize, InSize, ResizedColors, bLinearSpace, bForceOpaqueOutput);

		Colors = MoveTemp(ResizedColors);
	}

	// Scene renders (eg, generated thumbnails) don't write alpha, so make fully transparent images opaque instead of invisible.
	if (Algo::AllOf(Colors, [](const FColor& Color) { return Color.A == 0; }))
	{
		for (FColor& Color : Colors)
		{
			Color.A = 255;
		}
	}

	// Compress the image data
	TArray64<uint8> CompressedBitmap;
	FImageUtils::PNGCompressImageArray(InSize, InSize, TArrayView64<const FColor>(Colors.GetData(), Colors.Num()), CompressedBitmap);
	
	// Ensure destination directory exists
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*ThumbnailDirectory))
	{
		PlatformFile.CreateDirectoryTree(*ThumbnailDirectory);
	}

	// Write to disk as a PNG to maintain transparency
	if (!FFileHelper::SaveArrayToFile(CompressedBitmap, *InThumbnailPath))
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Log, "WriteThumbnailToDisk failed because image data could not be written to %ls.", *InThumbnailPath);
#endif
		return false;
	}

	return true;
}

// Worker-thread-safe: builds JSON from pre-resolved payload fields and writes it to disk.
// Engine version is read here because it is pure file I/O and does not need the game thread.
static bool WriteMetadataToDisk(const FExtractMetadataPayload& InPayload)
{
	const FString MetadataDirectory = FPaths::GetPath(InPayload.MetadataPath);

	// Build JsonObject
	TArray<TSharedPtr<FJsonValue>> JsonTagsArray;
	JsonTagsArray.Reserve(InPayload.Tags.Num());
	for (const TPair<FName, FString>& Tag : InPayload.Tags)
	{
		TSharedRef<FJsonObject> JsonTag = MakeShareable(new FJsonObject);
		JsonTag->SetStringField(TEXT("name"), Tag.Key.ToString());
		JsonTag->SetStringField(TEXT("value"), Tag.Value);
		JsonTagsArray.Add(MakeShareable(new FJsonValueObject(JsonTag)));
	}

	TArray<TSharedPtr<FJsonValue>> JsonDepsArray;

	TSharedRef<FJsonObject> JsonData = MakeShareable(new FJsonObject);
	JsonData->SetArrayField(TEXT("tags"), JsonTagsArray);
	JsonData->SetArrayField(TEXT("deps"), JsonDepsArray);
	JsonData->SetStringField(TEXT("name"), InPayload.AssetName);
	JsonData->SetStringField(TEXT("class"), InPayload.AssetClass);
	JsonData->SetStringField(TEXT("class_name"), InPayload.AssetClassName);
	JsonData->SetStringField(TEXT("class_color"), InPayload.AssetClassColor);
	JsonData->SetStringField(TEXT("engine_version"), GetAssetEngineVersion(InPayload.PackagePath, FAssetData()));

	// Write Json to disk
	auto JsonString = FString();
	auto JsonWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&JsonString);
	if (!FJsonSerializer::Serialize(JsonData, JsonWriter))
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Log, "WriteMetadataToDisk failed because FJsonSerializer::Serialize failed.");
#endif
		return false;
	}

	// Ensure destination directory exists
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*MetadataDirectory))
	{
		PlatformFile.CreateDirectoryTree(*MetadataDirectory);
	}

	if (!FFileHelper::SaveStringToFile(JsonString, *InPayload.MetadataPath))
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Log, "WriteMetadataToDisk failed because SaveStringToFile %ls failed.", *InPayload.MetadataPath);
#endif
		return false;
	}

	return true;
}

// Phase 1: must run on the game thread.
static bool ExtractMetadataPhase1(FExtractMetadataPayload& InOutPayload)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::Phase1);
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*InOutPayload.PackagePath);

	check(IsInGameThread());

	const FString& InPackagePath = InOutPayload.PackagePath;
	const FString& InMetadataPath = InOutPayload.MetadataPath;
	const FString& InThumbnailPath = InOutPayload.ThumbnailPath;

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	FString PackageName;
	if (!FPackageName::TryConvertFilenameToLongPackageName(InPackagePath, PackageName))
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Log, "ExtractMetadata failed because TryConvertFilenameToLongPackageName %ls failed.", *InPackagePath);
#endif
		return false;
	}

	TArray<FAssetData> AssetDatas;
	if (!AssetRegistry.GetAssetsByPackageName(*PackageName, AssetDatas, true) || AssetDatas.Num() == 0)
	{
#if UE_BUILD_DEBUG
		UE_LOGF(LogSourceControl, Log, "ExtractMetadata failed because GetAssetsByPackageName %ls failed.", *InPackagePath);
#endif
		return false;
	}

	const FAssetData& AssetData = AssetDatas[0];

	// For everything, inspect its own asset data.
	TArray<FAssetData> AssetDatasForMetadata;
	AssetDatasForMetadata.Add(AssetDatas[0]);

	TArray<FAssetData> AssetDatasForThumbnail;
	AssetDatasForThumbnail.Add(AssetDatas[0]);

	// For actors, try to find the asset it references for generating the thumbnail.
	const bool bIsActorPackage = (InPackagePath.Contains(FPackagePath::GetExternalActorsFolderName()));
	if (bIsActorPackage)
	{
		const bool bIsPackageLoaded = AssetData.IsAssetLoaded();

		double StartTime = FPlatformTime::Seconds();
		UPackage* Package = AssetData.GetPackage();
		double ElapsedTime = FPlatformTime::Seconds() - StartTime;

		if (!bIsPackageLoaded)
		{
			UE_LOGF(LogSourceControl, Verbose, "Metadata extraction loading '%ls' took %0.2f sec.", *PackageName, ElapsedTime);
		}

		if (Package != nullptr)
		{
			if (AActor* Actor = AActor::FindActorInPackage(Package))
			{
				bool bFoundOverride = false;

				// If BrowseToAssetOverride is set, then use the asset it points to.
				{
					FAssetData OverrideAssetData;
					if (UBrowseToAssetOverrideSubsystem::Get()->TryGetBrowseToAssetOverride(Actor, OverrideAssetData))
					{
						AssetDatasForThumbnail.Emplace(OverrideAssetData);
						bFoundOverride = true;
					}
				}

				if (!bFoundOverride)
				{
					// Lower-priority fallbacks first: referenced content (e.g. the StaticMesh a
					// placed actor uses). These survive cooking because they live in their own
					// asset packages, so they cover the cooked-editor case where the Blueprint
					// thumbnail lookup below can't find anything.
					{
						TArray<UObject*> Objects;
						if (Actor->GetReferencedContentObjects(Objects) && Objects.Num() > 0)
						{
							AssetDatasForThumbnail.Emplace(FAssetData(Objects[0]));
						}

						TArray<FSoftObjectPath> SoftObjects;
						if (Actor->GetSoftReferencedContentObjects(SoftObjects) && SoftObjects.Num() > 0)
						{
							for (const FSoftObjectPath& SoftObject : SoftObjects)
							{
								FAssetData SoftObjectAssetData = AssetRegistry.GetAssetByObjectPath(SoftObject);
								if (SoftObjectAssetData.IsValid())
								{
									AssetDatasForThumbnail.Emplace(SoftObjectAssetData);
									break;
								}
							}
						}
					}

					// Higher-priority candidates last (tried first by the reverse iteration below):
					// the BP / BPGC the actor was spawned from. ClassGeneratedBy is WITH_EDITORONLY_DATA
					// + SkipSerialization so it is always null in cooked packages — the BPGC fallback
					// is what matters there.
					if (UBlueprint* GeneratingBP = Cast<UBlueprint>(Actor->GetClass()->ClassGeneratedBy))
					{
						AssetDatasForThumbnail.Emplace(FAssetData(GeneratingBP));
					}
					else if (UBlueprintGeneratedClass* BlueprintGeneratedClass = Cast<UBlueprintGeneratedClass>(Actor->GetClass()))
					{
						AssetDatasForThumbnail.Emplace(FAssetData(BlueprintGeneratedClass));
					}
				}
			}
		}
	}

	// For actors and assets, inspect the CustomThumbnail property.
	for (int32 Index = 0, Count = AssetDatasForThumbnail.Num(); Index < Count; ++Index)
	{
		FString CustomThumbnailTagValue;
		if (AssetDatasForThumbnail[Index].GetTagValue(FAssetThumbnailPool::CustomThumbnailTagName, CustomThumbnailTagValue))
		{
			if (FPackageName::IsValidObjectPath(CustomThumbnailTagValue))
			{
				const FAssetData CustomAssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(CustomThumbnailTagValue));
				if (CustomAssetData.IsValid())
				{
					AssetDatasForThumbnail.Emplace(CustomAssetData);
				}
			}
		}
	}

	FAssetData AssetDataForMetadata;
	FAssetData AssetDataForThumbnail;

	if (InMetadataPath.Len() > 0)
	{
		for (int32 Index = AssetDatasForMetadata.Num() - 1; Index >= 0; Index--)
		{
			if (ExtractTags(AssetRegistry, InPackagePath, AssetDatasForMetadata[Index], InOutPayload.Tags))
			{
				AssetDataForMetadata = AssetDatasForMetadata[Index];
				break;
			}
		}
	}

	if (InThumbnailPath.Len() > 0)
	{
		if (InOutPayload.Thumbnail.IsEmpty() && CVarLoreRevisionControlMetadataEnableThumbnailExtraction.GetValueOnGameThread())
		{
			for (int32 Index = AssetDatasForThumbnail.Num() - 1; Index >= 0; Index--)
			{
				if (ExtractThumbnail(AssetRegistry, InPackagePath, AssetDatasForThumbnail[Index], InOutPayload.Thumbnail))
				{
					AssetDataForThumbnail = AssetDatasForThumbnail[Index];
					break;
				}
			}
		}

		if (InOutPayload.Thumbnail.IsEmpty() && CVarLoreRevisionControlMetadataEnableThumbnailGeneration.GetValueOnGameThread())
		{
			for (int32 Index = AssetDatasForThumbnail.Num() - 1; Index >= 0; Index--)
			{
				if (GenerateThumbnail(AssetRegistry, InPackagePath, AssetDatasForThumbnail[Index], InOutPayload.Thumbnail))
				{
					AssetDataForThumbnail = AssetDatasForThumbnail[Index];
					break;
				}
			}
		}
	}

	// Resolve the strings that need IAssetTools / UActorFolder while still on the game thread.
	if (AssetDataForMetadata.IsValid())
	{
		InOutPayload.bHasMetadata = true;
		InOutPayload.AssetName = GetAssetName(InPackagePath, AssetDataForMetadata);
		InOutPayload.AssetClass = AssetDataForMetadata.AssetClassPath.ToString();
		InOutPayload.AssetClassName = GetAssetClassName(InPackagePath, AssetDataForMetadata);
		InOutPayload.AssetClassColor = GetAssetClassColor(InPackagePath, AssetDataForMetadata);
	}

	if (AssetDataForThumbnail.IsValid() && !InOutPayload.Thumbnail.IsEmpty())
	{
		InOutPayload.bHasThumbnail = true;
	}

	return true;
}

// Phase 2: can run on any worker-thread.
static bool ExtractMetadataPhase2(FExtractMetadataPayload& InOutPayload)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata::Phase2);
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*InOutPayload.PackagePath);

	if (InOutPayload.bHasMetadata && InOutPayload.MetadataPath.Len() > 0)
	{
		if (WriteMetadataToDisk(InOutPayload))
		{
			InOutPayload.bWroteMetadata = true;
			InOutPayload.WrittenMetadataPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*InOutPayload.MetadataPath);
		}
	}

	if (InOutPayload.bHasThumbnail && InOutPayload.ThumbnailPath.Len() > 0)
	{
		if (WriteThumbnailToDisk(FAssetData(), InOutPayload.PackagePath, InOutPayload.ThumbnailPath, InOutPayload.Thumbnail))
		{
			InOutPayload.bWroteThumbnail = true;
			InOutPayload.WrittenThumbnailPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*InOutPayload.ThumbnailPath);
		}
	}

	return true;
}

bool ExtractMetadata(const FString& InPackagePath, const FString& InMetadataPath, const FString& InThumbnailPath)
{
	FString DummyAssetName;
	FString DummyAssetClass;
	return ExtractMetadata(InPackagePath, InMetadataPath, InThumbnailPath, DummyAssetName, DummyAssetClass);
}

bool ExtractMetadata(const FString& InPackagePath, const FString& InMetadataPath, const FString& InThumbnailPath, FString& OutAssetName, FString& OutAssetClass)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata);

	check(IsInGameThread());

	FExtractMetadataPayload Payload;
	Payload.PackagePath = InPackagePath;
	Payload.MetadataPath = InMetadataPath;
	Payload.ThumbnailPath = InThumbnailPath;

	if (!ExtractMetadataPhase1(Payload))
	{
		return false;
	}

	if (!ExtractMetadataPhase2(Payload))
	{
		return false;
	}

	OutAssetName = Payload.AssetName;
	OutAssetClass = Payload.AssetClass;

	if (InMetadataPath.Len() > 0 && !Payload.bWroteMetadata)
	{
		return false;
	}
	if (InThumbnailPath.Len() > 0 && !Payload.bWroteThumbnail)
	{
		return false;
	}

	return true;
}

void ExtractMetadata(
	const TArray<FString>& InFiles,
	TArray<FString>& OutMetaFiles,
	TArray<FString>& OutAssetNames,
	TArray<FString>& OutAssetClasses,
	TArray<FString>& OutMetaJsonPaths,
	TArray<FString>& OutThumbnailPaths,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(LoreSourceControl::ExtractMetadata);

	// Two-phase pipeline:
	//   Phase 1 runs on the game thread (asset registry / IAssetTools / UObject access). 
	//   Phase 2 runs on any worker (JSON serialize, PNG compress, file I/O) and is gated on its
	//   Phase 1 task completing via Prerequisites. Phase 2 of file N can therefore overlap with
	//   Phase 1 of file N+1 to maximize I/O throughput.

	TArray<TSharedRef<FExtractMetadataPayload>> Payloads;
	TArray<UE::Tasks::FTask> Tasks;
	Payloads.Reserve(InFiles.Num());
	Tasks.Reserve(InFiles.Num());

	for (const FString& File : InFiles)
	{
		if (!FPackageName::IsPackageFilename(File) || !FPaths::FileExists(File))
		{
			continue;
		}

		TSharedRef<FExtractMetadataPayload> Payload = MakeShared<FExtractMetadataPayload>();
		Payload->PackagePath = File;
		Payload->MetadataPath = LoreSourceControlUtils::GetIntermediateMetadataPath(File);
		Payload->ThumbnailPath = LoreSourceControlUtils::GetIntermediateThumbnailPath(File);

		UE::Tasks::FTask Phase1 = LoreSourceControlTasks::ExecuteOnGameThread(UE_SOURCE_LOCATION,
			[Payload]()
			{
				ExtractMetadataPhase1(*Payload);
			}
		);

		UE::Tasks::FTask Phase2 = LoreSourceControlTasks::Execute(UE_SOURCE_LOCATION,
			[Payload]()
			{
				ExtractMetadataPhase2(*Payload);
			},
			{ Phase1 }
		);

		Payloads.Add(Payload);
		Tasks.Add(Phase2);
	}

	UE::Tasks::Wait(Tasks);

	OutMetaFiles.Reserve(Payloads.Num());
	OutAssetNames.Reserve(Payloads.Num());
	OutAssetClasses.Reserve(Payloads.Num());
	OutMetaJsonPaths.Reserve(Payloads.Num());
	OutThumbnailPaths.Reserve(Payloads.Num());

	for (const TSharedRef<FExtractMetadataPayload>& Payload : Payloads)
	{
		const bool bHasOutput =
			Payload->AssetName.Len() > 0 ||
			Payload->AssetClass.Len() > 0 ||
			Payload->WrittenMetadataPath.Len() > 0 ||
			Payload->WrittenThumbnailPath.Len() > 0;
		if (!bHasOutput)
		{
			continue;
		}

		OutMetaFiles.Emplace(Payload->PackagePath);
		OutAssetNames.Emplace(Payload->AssetName);
		OutAssetClasses.Emplace(Payload->AssetClass);
		OutMetaJsonPaths.Emplace(Payload->WrittenMetadataPath);
		OutThumbnailPaths.Emplace(Payload->WrittenThumbnailPath);
	}
}

}