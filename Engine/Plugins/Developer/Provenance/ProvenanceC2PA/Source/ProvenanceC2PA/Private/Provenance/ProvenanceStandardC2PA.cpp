// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/ProvenanceStandardC2PA.h"

#include "C2pa/KeyConstantsC2PA.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Data/AssetDataC2PA.h"
#include "Provenance/Data/AssetDataSerializationUtils.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/History/PerActionType/CreationByHumanDetails.h"
#include "Provenance/Write/HistoryRecordUtils.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/RecordedPromptUtils.h"
#include "Provenance/UnrealDataProvenanceC2PA.h"
#include "Provenance/Utils/ActionMetaDataBuilder.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/C2paFFI.h"
#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "C2pa/Format/FileFormatUtilsC2PA.h"
#include "C2pa/Signing/ManifestVerificationUtils.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"
#include "Provenance/ContentFileProvenanceC2PA.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Build/ParentArchiveUtils.h"
#include "Provenance/Store/WorkingStoreUtils.h"
#include "Templates/SharedPointer.h"
#include "Provenance/Utils/ActionMetaDataBuilder.h"
#include "Provenance/Write/ActionBuilderC2PA.h"
#include "Templates/UniquePtr.h"

namespace UE::ProvenanceC2PA::CreateStandardDetail
{
/**
 * Nothing shared between the two creation paths any more.
 *
 * Starting an asset's provenance used to mean starting a C2PA working store, which needed a context, a definition and a
 * callback to add inputs through. It now means putting one entry in an array, so each path says what it records and
 * there is nothing left in the middle worth naming.
 */
}

namespace UE::ProvenanceC2PA::ReadEmbeddedDetail
{
/**
 * Reads the whole file into memory, from wherever the handle happens to be.
 *
 * In full rather than streamed because what comes back keeps the bytes: the store is read out of them now, a prompt's
 * text is read out of them later, and holding them is what lets the caller close the handle straight afterwards.
 *
 * @return Whether OutContent was filled.
 */
static bool ReadWholeFile(IFileHandle& InContentFile, TArray<uint8>& OutContent)
{
	if (!InContentFile.Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not rewind the file, so its provenance could not be read.");
		return false;
	}

	const int64 Size = InContentFile.Size();
	if (Size <= 0 || Size > MAX_int32)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The file is %" INT64_FMT " bytes, which is not a size that can be read into memory in one piece.", Size);
		return false;
	}

	OutContent.SetNumUninitialized(static_cast<int32>(Size));
	if (!InContentFile.Read(OutContent.GetData(), Size))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read the file, so its provenance could not be read either.");
		return false;
	}

	return true;
}

/** @return The store the file carries, or null if it carries none or it could not be read. */
static TSharedPtr<FJsonObject> ReadStoreFromFile(const TArray<uint8>& InContent, FStringView InFormat)
{
	const FManifestStoreSourceC2PA Source{
		.Bytes = InContent,
		// An empty format asks the library to work the media type out from the bytes, which reading supports.
		.MediaType = FString(InFormat),
		// Verified, unlike a working store archive: what a file claims is only worth reporting if its signature backs it.
		.bVerify = true,
		// Most files carry no provenance at all, and being handed one of those is an answer rather than a fault.
		.bExpectsStore = false };

	return WorkingStoreUtils::ReadStore(Source);
}
}

namespace UE::ProvenanceC2PA::ImportEmbeddedDetail
{
/** @return The manifest the file carries, or unset if it carries none or could not be read. */
static TOptional<FString> ReadDetailedJson(C2paFFI::C2paContext& InContext, IFileHandle& InContentFile, FStringView InFormat)
{
	const TUniquePtr<FC2paFileHandleStream> FileStream = FC2paFileHandleStream::Create(InContentFile);
	if (!FileStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the file in a C2PA stream. %ls", *C2paErrorUtils::ConsumeLastError());
		return {};
	}

	// An empty format asks the library to detect the media type from the file's contents, which reading supports.
	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);

	C2paFFI::FC2paReader* const UnboundReader = C2paFFI::c2pa_reader_from_context(&InContext);
	if (!UnboundReader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA reader. %ls", *C2paErrorUtils::ConsumeLastError());
		return {};
	}

	// c2pa_reader_with_stream consumes the reader it is given and hands back a new one, releasing the
	// original on failure too, so UnboundReader must never be freed here.
	C2paFFI::FC2paReader* const StreamReader = C2paFFI::c2pa_reader_with_stream(UnboundReader, reinterpret_cast<const char*>(FormatUtf8.Get()), FileStream->GetStream());
	if (!StreamReader)
	{
		// A file that simply carries no manifest lands here as well, which is the expected case for most imports.
		UE_LOGF(LogProvenanceC2PA, Verbose, "No C2PA data read from the file. %ls", *C2paErrorUtils::ConsumeLastError());
		return {};
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(StreamReader); };

	char* const ManifestJson = C2paFFI::c2pa_reader_detailed_json(StreamReader);
	if (!ManifestJson)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not serialize the C2PA manifest to JSON. %ls", *C2paErrorUtils::ConsumeLastError());
		return {};
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(ManifestJson); };

	return FString(UTF8_TO_TCHAR(ManifestJson));
}

/** Records that importing changed the content's format. Shared by importing from an embedded manifest and from a sidecar. */
static void RecordImportConversion(FAssetDataC2PA& InOutAssetData)
{
	// The conversion is the import itself: from here on the asset holds Unreal's own representation and not the bytes that
	// arrived, so every manifest signed against it has to say so. Recorded now rather than at export, which would miss the
	// signature written into the .uasset entirely.
	const AssetProvenance::FUnrealActionData ActionData;
	HistoryRecordUtils::AppendAction(InOutAssetData.History, ERecordedActionType::Converted, ActionData, {}, FInstancedStruct());
}

/**
 * Captures the imported file as the version this asset continues, and records that importing changed its format.
 *
 * @return Whether the asset has provenance worth attaching. A parent that could not be captured cannot be captured
 * later either - Unreal converts the bytes straight afterwards - so there is nothing to go ahead with.
 */
static bool CaptureImportedFile(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	FAssetDataC2PA& InOutAssetData)
{
	// Reading the manifest consumed the file to its end, and capturing the parent needs it from the top.
	if (!InContentFile.Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not rewind the imported file, so its provenance could not be captured.");
		return false;
	}

	if (!ParentArchiveUtils::CaptureFromContentFile(InContext, InContentFile, InFormat, InOutAssetData.ParentIngredientArchive))
	{
		const FString Format(InFormat);
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not capture the imported file as this asset's parent using the format '%ls'.", *Format);
		return false;
	}

	RecordImportConversion(InOutAssetData);
	return true;
}
}

namespace UE::ProvenanceC2PA::SidecarDetail
{
/** @return Whether both files were read into memory, with the reason already logged if not. */
static bool ReadContentAndSidecar(
	IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat, TArray<uint8>& OutContent, TArray<uint8>& OutSidecar
	)
{
	// The library detects a format from the manifest embedded in the content, and there is none.
	if (InFormat.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Reading a sidecar needs the content's format, and none was given.");
		return false;
	}

	return ReadEmbeddedDetail::ReadWholeFile(InContentFile, OutContent) && ReadEmbeddedDetail::ReadWholeFile(InSidecarFile, OutSidecar);
}

/** @return Whether InSidecar is a manifest whose hash matches InContent. A sidecar paired with other content fails here. */
static bool DoesSidecarBindToContent(const TArray<uint8>& InContent, const TArray<uint8>& InSidecar, FStringView InFormat)
{
	const TSharedPtr<FJsonObject> Report = ManifestVerificationUtils::ValidateManifestAgainstContent(InContent, InFormat, InSidecar);
	if (!Report)
	{
		return false;
	}

	if (!ManifestVerificationUtils::DidDataHashMatch(Report.ToSharedRef()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The sidecar does not describe the content it was paired with, so it was not read.");
		return false;
	}

	return true;
}
}
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA
{
FProvenanceStandardC2PA::FProvenanceStandardC2PA(
	TAttribute<FSigningSettingsC2PA> InSigningSettings,
	TAttribute<FEngineIdentitySettings> InEngineIdentitySettings,
	TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings,
	TAttribute<AssetProvenance::FSensitiveDataSettings> InSensitiveDataSettings)
	: SigningSettings(MoveTemp(InSigningSettings))
	, EngineIdentitySettings(MoveTemp(InEngineIdentitySettings))
	, ThumbnailSettings(MoveTemp(InThumbnailSettings))
	, SensitiveDataSettings(MoveTemp(InSensitiveDataSettings))
{
}

TUniquePtr<AssetProvenance::IDataProvenance> FProvenanceStandardC2PA::CreateNew(
	TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild,
	AssetProvenance::ECreationSourceType InSourceType)
{
	AssetProvenance::FActionMetaDataBuilder Builder;
	InBuild(Builder);

	// Before anything is recorded, so that a callback naming something a manifest cannot carry starts no history at all.
	if (!HistoryRecordUtils::CanRecordActionData(Builder.Data))
	{
		return nullptr;
	}

	// No library call at all, and no parent: an asset authored in Unreal continues nothing, which is what makes it the one
	// shape allowed to say it was created. Names no ingredients either - only a generative creation may.
	FCreationByHumanDetails Details;
	Details.SourceType = InSourceType;

	FAssetDataC2PA AssetData;
	HistoryRecordUtils::AppendAction(
		AssetData.History, ERecordedActionType::CreatedByHuman, Builder.Data, Builder.SensitiveCustomDataIds, FInstancedStruct::Make(Details)
		);

	return MakeUnique<FUnrealDataProvenanceC2PA>(
		MoveTemp(AssetData), SigningSettings, EngineIdentitySettings, ThumbnailSettings, SensitiveDataSettings
		);
}

TUniquePtr<AssetProvenance::IDataProvenance> FProvenanceStandardC2PA::CreateNewByAI(
	TFunctionRef<void(AssetProvenance::IActionBuilder&)> InBuild,
	TOptional<AssetProvenance::FAIUsageDisclosure> InDisclosure,
	TOptional<AssetProvenance::FPromptArgs> InPrompt)
{
#if WITH_C2PA
	// Nothing recorded yet, so nothing for an identifier to collide with and no ingredient for AddExistingIngredient to
	// find. This is the one path where that call can never succeed.
	FAssetDataC2PA AssetData;
	FActionBuilderC2PA Builder(AssetData.History);
	InBuild(Builder);

	// Before anything is recorded, so that a callback naming something a manifest cannot carry starts no history at all.
	if (!HistoryRecordUtils::CanRecordActionData(Builder.Data))
	{
		return nullptr;
	}

	// The inputs the model consumed have to be read while they exist, and this is the only moment they can be recorded
	// at all: a manifest holds at most one created-or-opened action, so there is no second chance to name them.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	if (!CapturePendingIngredients(*Context, Builder, EIngredientRelationshipC2PA::InputTo, AssetData.History))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not capture what the model was given, so no provenance data was created.");
		return nullptr;
	}

	// No source type: a generative creation states one thing and only one, so it is a constant rather than a choice.
	FCreationByAIDetails Details;
	RecordedPromptUtils::RecordPrompt(Details, InPrompt);
	Details.DisclosureIndex = InDisclosure
		? HistoryRecordUtils::FindOrAddDisclosure(AssetData.History, *InDisclosure)
		: INDEX_NONE;
	Details.InputIngredientIds = Builder.GetIngredientIds();

	HistoryRecordUtils::AppendAction(
		AssetData.History, ERecordedActionType::CreatedByAI, Builder.Data, Builder.SensitiveCustomDataIds, FInstancedStruct::Make(Details));

	return MakeUnique<FUnrealDataProvenanceC2PA>(
		MoveTemp(AssetData), SigningSettings, EngineIdentitySettings, ThumbnailSettings, SensitiveDataSettings
		);
#else
	UE_LOGF(LogProvenanceC2PA, Warning, "This build has no C2PA library, so what the model was given cannot be captured and no provenance data can be created.");
	return nullptr;
#endif
}

TArray<AssetProvenance::FFileFormat> FProvenanceStandardC2PA::GetFormatsSupportedForReading() const
{
#if WITH_C2PA
	return FileFormatUtils::GetReadableFormats();
#else
	return {};
#endif
}

TUniquePtr<AssetProvenance::IContentFileProvenance> FProvenanceStandardC2PA::ReadEmbedded(IFileHandle& InContentFile, FStringView InFormat)
{
#if WITH_C2PA
	TArray<uint8> Content;
	if (!ReadEmbeddedDetail::ReadWholeFile(InContentFile, Content))
	{
		return nullptr;
	}

	// Read here rather than left to the object below, so that a file carrying nothing comes back as null rather than as
	// an object with nothing to say.
	TSharedPtr<FJsonObject> Store = ReadEmbeddedDetail::ReadStoreFromFile(Content, InFormat);
	if (!Store)
	{
		return nullptr;
	}

	return MakeUnique<FContentFileProvenanceC2PA>(MoveTemp(Content), TArray<uint8>(), FString(InFormat), MoveTemp(Store), EngineIdentitySettings);
#else
	return nullptr;
#endif
}

TUniquePtr<AssetProvenance::IDataProvenance> FProvenanceStandardC2PA::ImportEmbedded(IFileHandle& InContentFile, FStringView InFormat)
{
#if WITH_C2PA
	// No need to check that the library loaded: FProvenanceC2PAModule only constructs and registers this standard
	// once it has a handle to the DLL, so holding one of these already implies the calls below are safe to make.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	const TOptional<FString> DetailedJson = ImportEmbeddedDetail::ReadDetailedJson(*Context, InContentFile, InFormat);
	if (!DetailedJson)
	{
		return nullptr;
	}

	UE_LOGF(LogProvenanceC2PA, Verbose, "Imported C2PA manifest: %ls", **DetailedJson);

	// Read above only to know the file has provenance worth continuing, and to have it in the log. No copy is kept: what
	// the asset carries is the parent captured below, and a manifest read at import time would freeze the answer there and
	// never show anything signed since.
	FAssetDataC2PA AssetData;
	if (!ImportEmbeddedDetail::CaptureImportedFile(*Context, InContentFile, InFormat, AssetData))
	{
		return nullptr;
	}

	return MakeUnique<FUnrealDataProvenanceC2PA>(
		MoveTemp(AssetData), SigningSettings, EngineIdentitySettings, ThumbnailSettings, SensitiveDataSettings
		);
#else
	return nullptr;
#endif
}

TArray<AssetProvenance::FFileFormat> FProvenanceStandardC2PA::GetFormatsSupportedForEmbedding() const
{
#if WITH_C2PA
	return FileFormatUtils::GetEmbeddableFormats();
#else
	return {};
#endif
}

AssetProvenance::FSidecarFileInfo FProvenanceStandardC2PA::GetSidecarInfo() const
{
	return AssetProvenance::FSidecarFileInfo{
		.FileExtension = Keys::Standard::SidecarFileExtension,
		.MimeType = Keys::Standard::ManifestStoreMimeType
	};
}

TUniquePtr<AssetProvenance::IContentFileProvenance> FProvenanceStandardC2PA::ReadSidecar(
	IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat
	)
{
#if WITH_C2PA
	TArray<uint8> Content;
	TArray<uint8> Sidecar;
	if (!SidecarDetail::ReadContentAndSidecar(InContentFile, InSidecarFile, InFormat, Content, Sidecar))
	{
		return nullptr;
	}

	// Reading the store alone would accept a sidecar paired with the wrong content and report it as that content's history.
	if (!SidecarDetail::DoesSidecarBindToContent(Content, Sidecar, InFormat))
	{
		return nullptr;
	}

	const FManifestStoreSourceC2PA Source{ .Bytes = Content, .MediaType = FString(InFormat), .DetachedManifest = &Sidecar, .bVerify = true };
	TSharedPtr<FJsonObject> Store = WorkingStoreUtils::ReadStore(Source);
	if (!Store)
	{
		return nullptr;
	}

	return MakeUnique<FContentFileProvenanceC2PA>(MoveTemp(Content), MoveTemp(Sidecar), FString(InFormat), MoveTemp(Store), EngineIdentitySettings);
#else
	return nullptr;
#endif
}

TUniquePtr<AssetProvenance::IDataProvenance> FProvenanceStandardC2PA::ImportSidecar(
	IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat
	)
{
#if WITH_C2PA
	TArray<uint8> Content;
	TArray<uint8> Sidecar;
	if (!SidecarDetail::ReadContentAndSidecar(InContentFile, InSidecarFile, InFormat, Content, Sidecar))
	{
		return nullptr;
	}

	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	// Fails for a sidecar that does not bind to the content, so the asset never continues a history that is not its own.
	FAssetDataC2PA AssetData;
	if (!ParentArchiveUtils::CaptureWithDetachedManifest(*Context, Content, InFormat, Sidecar, AssetData.ParentIngredientArchive))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not capture the content and its sidecar as this asset's parent.");
		return nullptr;
	}

	ImportEmbeddedDetail::RecordImportConversion(AssetData);
	return MakeUnique<FUnrealDataProvenanceC2PA>(
		MoveTemp(AssetData), SigningSettings, EngineIdentitySettings, ThumbnailSettings, SensitiveDataSettings
		);
#else
	return nullptr;
#endif
}

TUniquePtr<AssetProvenance::IDataProvenance> FProvenanceStandardC2PA::LoadProvenanceData(FArchive& InProvenanceArchive)
{
	// Reading the stored state needs no C2PA library call, so this works even in a build without the library.
	FAssetDataC2PA AssetData;
	if (!AssetDataSerializationUtils::LoadAssetData(InProvenanceArchive, AssetData))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The C2PA data stored with the asset could not be read.");
		return nullptr;
	}

	return MakeUnique<FUnrealDataProvenanceC2PA>(
		MoveTemp(AssetData), SigningSettings, EngineIdentitySettings, ThumbnailSettings, SensitiveDataSettings
		);
}
}
