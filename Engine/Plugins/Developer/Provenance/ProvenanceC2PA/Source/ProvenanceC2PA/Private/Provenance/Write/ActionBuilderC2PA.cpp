// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Write/ActionBuilderC2PA.h"

#if WITH_C2PA

#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/Format/NamespacedKeyUtilsC2PA.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "C2pa/Stream/C2paMemoryStream.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/IConsoleManager.h"
#include "LogProvenanceC2PA.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Data/Unreal/IngredientFile.h"
#include "Provenance/Data/History/ArchivedIngredient.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Provenance/Payload/ActionCustomDataUtils.h"
#include "Provenance/Write/HistoryRecordUtils.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::ProvenanceC2PA::ActionBuilderDetail
{
static TAutoConsoleVariable<bool> CVarValidateCapturedIngredients(
	TEXT("c2pa.validateCapturedIngredients"),
	true,
	TEXT("Reads provenance data captured from another asset back as a manifest store when it is named as an ingredient, so "
	  "that data nothing can be recorded from is refused while the caller can still act on it. Costs a context build and a "
	  "full store parse per action naming one, which is the reason to turn it off: doing so buys that time back, and pays "
	  "for it by moving the failure to signing, where the ingredient is already recorded and cannot be removed.")
	);

static TValueOrError<void, AssetProvenance::FAddIngredientError> MakeFailure(AssetProvenance::EAddIngredientErrorCode InErrorCode)
{
	return MakeError(AssetProvenance::FAddIngredientError(InErrorCode));
}

/**
 * @return InIngredientData, named by us where the caller named it nothing.
 *
 * A caller with no use for the identifier still needs the ingredient to have one: it is the label an action's
 * ingredientIds resolves against at claim build, and an action naming nothing records nothing at all. Generated rather
 * than derived from the content, so that the same file named twice is two ingredients rather than a collision.
 *
 * Nothing hands the generated identifier back, which is the point: an ingredient nobody named is one nobody can name
 * again, and AddExistingIngredient will not find it.
 */
static AssetProvenance::FUnrealIngredientData WithIdFallback(const AssetProvenance::FUnrealIngredientData& InIngredientData)
{
	if (!InIngredientData.ID.IsEmpty())
	{
		return InIngredientData;
	}

	AssetProvenance::FUnrealIngredientData Data = InIngredientData;
	Data.ID = FString(Keys::Unreal::Ingredients::UnnamedIdPrefix) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	return Data;
}

/**
 * @return Whether InId can be recorded as a new ingredient, reporting why not.
 *
 * Two ingredients sharing an identifier merge into one, so the second would discard the first without saying so.
 *
 * Never sees an empty identifier: one the caller left blank has been filled in by WithIdFallback before this runs.
 */
static bool HoldsIngredient(const FManifestHistory& InHistory, FStringView InId)
{
	// Case sensitively, since an identifier reaches a manifest as written and two differing only in case are two
	// ingredients rather than one.
	return InHistory.Ingredients.ContainsByPredicate([InId](const FArchivedIngredient& InIngredient)
	{
		return FStringView(InIngredient.ID).Equals(InId, ESearchCase::CaseSensitive);
	});
}

static TValueOrError<void, AssetProvenance::FAddIngredientError> CheckNewId(
	FStringView InId,
	TConstArrayView<FString> InAlreadyNamed,
	const FManifestHistory& InHistory)
{
	if (!NamespacedKeyUtils::IsValidLabel(InId))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "'%.*ls' cannot name an ingredient. It has to read as one or more names separated by periods, each starting with a letter and made up of letters, digits, underscores and dashes.",
			InId.Len(), InId.GetData());
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidId);
	}

	if (InAlreadyNamed.ContainsByPredicate([InId](const FString& InNamed) { return FStringView(InNamed).Equals(InId, ESearchCase::CaseSensitive); }))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This action already names an ingredient called '%.*ls'.", InId.Len(), InId.GetData());
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::DuplicateId);
	}

	if (HoldsIngredient(InHistory, InId))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The manifest already holds an ingredient called '%.*ls'. Name the existing one instead of recording a second.",
			InId.Len(), InId.GetData());
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::DuplicateId);
	}

	return MakeValue();
}

/**
 * @return Whether the data attached to an ingredient can be written into a manifest, reporting why not.
 *
 * Checked here rather than left to the write, which happens at signing, by which point the ingredient is recorded and
 * nothing removes it. Only the keys can be wrong: an entry holding no struct is dropped rather than refused.
 * @see ActionCustomData::ToPayloadTexts and UnrealCustomData::WriteCustomData, which is what would fail.
 */
static TValueOrError<void, AssetProvenance::FAddIngredientError> CheckCustomDataKeys(
	FStringView InId,
	const TMap<FString, FInstancedStruct>& InCustomData)
{
	for (const TPair<FString, FInstancedStruct>& Entry : InCustomData)
	{
		if (!NamespacedKeyUtils::IsValidLabel(Entry.Key))
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' cannot identify data attached to the ingredient '%.*ls'. It has to read as one or more names separated by periods, each starting with a letter and made up of letters, digits, underscores and dashes.",
				*Entry.Key, InId.Len(), InId.GetData()
				);
			return MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidCustomData);
		}
	}

	return MakeValue();
}

/** @return Whether InIngredient's public and sensitive custom data can be written into a manifest, reporting why not. */
static TValueOrError<void, AssetProvenance::FAddIngredientError> CheckCustomData(
	FStringView InId, const AssetProvenance::FIngredientArgs& InIngredient
	)
{
	for (const TPair<FString, FInstancedStruct>& Entry : InIngredient.SensitiveCustomData)
	{
		if (InIngredient.Data.CustomData.Contains(Entry.Key))
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' identifies both public and sensitive data attached to the ingredient '%.*ls'.",
				*Entry.Key, InId.Len(), InId.GetData()
				);
			return MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidCustomData);
		}
	}

	const TValueOrError<void, AssetProvenance::FAddIngredientError> PublicCheck = CheckCustomDataKeys(InId, InIngredient.Data.CustomData);
	if (PublicCheck.HasError())
	{
		return PublicCheck;
	}

	return CheckCustomDataKeys(InId, InIngredient.SensitiveCustomData);
}

/**
 * @return Whether InArchive reads back as a manifest store, which is all that can be asked of captured data.
 *
 * Whether the reader accepts the bytes is the whole answer. The validation state it reports is not: an archive's active
 * manifest is a placeholder claim bound to an empty asset, so it reads as Invalid however sound the rest of it is.
 *
 * Accepts either shape a capture produces - the single-ingredient archive an asset hands out, and the working store a
 * content file's capture writes - because reading is what tells them apart and neither is wrong here.
 */
static bool IsReadableManifestStore(C2paFFI::C2paContext& InContext, const TArray<uint8>& InArchive, FStringView InId)
{
	const TUniquePtr<FC2paMemoryStream> ArchiveStream = FC2paMemoryStream::CreateForRead(InArchive);
	if (!ArchiveStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the data captured for '%.*ls'. %ls",
			InId.Len(), InId.GetData(), *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	C2paFFI::FC2paReader* const UnboundReader = C2paFFI::c2pa_reader_from_context(&InContext);
	if (!UnboundReader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA reader to check the data captured for '%.*ls'. %ls",
			InId.Len(), InId.GetData(), *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	// c2pa_reader_with_stream consumes the reader it is given, releasing it on failure too, so UnboundReader must never be freed here.
	const auto MediaTypeUtf8 = StringCast<UTF8CHAR>(Keys::Standard::ManifestStoreMimeType);
	C2paFFI::FC2paReader* const StreamReader = C2paFFI::c2pa_reader_with_stream(
		UnboundReader, reinterpret_cast<const char*>(MediaTypeUtf8.Get()), ArchiveStream->GetStream()
		);
	if (!StreamReader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The data captured for '%.*ls' does not read back as provenance data, so there is nothing to record from it. %ls",
			InId.Len(), InId.GetData(), *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}
	C2paFFI::c2pa_free(StreamReader);

	return true;
}

/**
 * @return Whether what a capture handed over can be recorded as an ingredient, reporting why not.
 *
 * Checked while the caller can still act on it. Nothing removes a recorded ingredient, so data that only fails at
 * signing takes every later signature of the asset down with it.
 *
 * @param InOutReadContext The context to read through, created here on first use so that an action names however many
 * ingredients on one context, and an action naming none pays for nothing.
 */
static TValueOrError<void, AssetProvenance::FAddIngredientError> CheckCapturedData(
	FStringView InId,
	const TArray<uint8>& InCapturedData,
	C2paFFI::C2paContext*& InOutReadContext)
{
	if (InCapturedData.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The capture named as the ingredient '%.*ls' holds no data, so there is nothing to record from it.",
			InId.Len(), InId.GetData()
			);
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidCapturedData);
	}

	if (!CVarValidateCapturedIngredients.GetValueOnAnyThread())
	{
		UE_LOGF(LogProvenanceC2PA, Verbose, "c2pa.validateCapturedIngredients is off, so the data captured for '%.*ls' is recorded without being read back.",
			InId.Len(), InId.GetData()
			);
		return MakeValue();
	}

	if (!InOutReadContext)
	{
		InOutReadContext = C2paContextUtils::CreateWorkingStoreReadContext();
	}

	if (!InOutReadContext)
	{
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::GenericError);
	}

	if (!IsReadableManifestStore(*InOutReadContext, InCapturedData, InId))
	{
		return MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidCapturedData);
	}

	return MakeValue();
}

static FString SerializeIngredient(const TSharedRef<FJsonObject>& InIngredient)
{
	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(InIngredient, Writer);
	return Json;
}

/**
 * Turns a file into a single-ingredient archive, on a builder made and dropped for the purpose.
 *
 * The builder has to be live and never restored: c2pa_builder_write_ingredient_archive finds the ingredient by the label
 * the JSON gave it, and a builder rebuilt from an archive has relabelled everything after the assertions it read.
 *
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
static bool MakeArchiveFromContentFile(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	const AssetProvenance::FUnrealIngredientData& InIngredientData,
	const TSet<FString>& InSensitiveCustomDataIds,
	EIngredientRelationshipC2PA InRelationship,
	TArray<uint8>& OutArchive)
{
	/** Everything on the builder API reports success as 0 and every failure as -1. */
	constexpr int32 SuccessCode = 0;

	const TUniquePtr<FC2paFileHandleStream> ContentStream = FC2paFileHandleStream::Create(InContentFile);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the content of '%ls' in a C2PA stream. %ls",
			*InIngredientData.ID, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	C2paFFI::FC2paBuilder* const Builder = C2paFFI::c2pa_builder_from_context(&InContext);
	if (!Builder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA builder to capture '%ls'. %ls",
			*InIngredientData.ID, *C2paErrorUtils::ConsumeLastError());
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	// Marked entries are left out so the archive does not hold them. Signing does not read the archive's metadata: it
	// states the ingredient's metadata again from the History, and the library replaces the archive's whole with it.
	// TODO UE-407064: Write only the label and relationship into the archive; the History is the source of truth for the rest.
	TMap<FString, FString> CustomDataText = ActionCustomData::ToPayloadTexts(InIngredientData.CustomData);
	for (const FString& SensitiveId : InSensitiveCustomDataIds)
	{
		CustomDataText.Remove(SensitiveId);
	}
	const TSharedPtr<FJsonObject> Ingredient = IngredientMetaData::MakeIngredientObject(
		InIngredientData.ID, InIngredientData.Label, InIngredientData.Description, InIngredientData.Tags, CustomDataText, InRelationship
		);
	if (!Ingredient)
	{
		return false;
	}

	const FString IngredientJson = SerializeIngredient(Ingredient.ToSharedRef());
	const auto IngredientJsonUtf8 = StringCast<UTF8CHAR>(*IngredientJson);
	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);
	const int32 IngredientErrorCode = C2paFFI::c2pa_builder_add_ingredient_from_stream(
		Builder,
		reinterpret_cast<const char*>(IngredientJsonUtf8.Get()),
		reinterpret_cast<const char*>(FormatUtf8.Get()),
		ContentStream->GetStream()
		);
	if (IngredientErrorCode != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' could not be read as an ingredient using the format '%ls'. %ls",
			*InIngredientData.ID, *Format, *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	TArray<uint8> Archive;
	TUniquePtr<FC2paMemoryStream> ArchiveStream = FC2paMemoryStream::CreateForWrite(Archive);
	if (!ArchiveStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the archive buffer for '%ls'. %ls",
			*InIngredientData.ID, *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	// Found by the label the JSON above gave it, which is the caller's identifier prefixed, rather than by the identifier
	// itself. A builder keys its ingredients by label and knows nothing of the mirror.
	const FString IngredientLabel = IngredientMetaData::MakeCallerIngredientLabel(InIngredientData.ID);
	const auto IdUtf8 = StringCast<UTF8CHAR>(*IngredientLabel);
	const int32 ArchiveErrorCode = C2paFFI::c2pa_builder_write_ingredient_archive(
		Builder, reinterpret_cast<const char*>(IdUtf8.Get()), ArchiveStream->GetStream()
		);
	if (ArchiveErrorCode != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not capture '%ls' as an ingredient archive. %ls",
			*InIngredientData.ID, *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	// Released first, because the stream reaches straight into the array that is about to be moved out.
	ArchiveStream.Reset();
	OutArchive = MoveTemp(Archive);
	return true;
}

/**
 * @return InIngredientData, given a name for a person to read where it carried none.
 *
 * A file is the one ingredient we can always name, and the title is what a viewer renders, so leaving it blank would
 * show an empty row for the case that needs it least.
 */
static AssetProvenance::FUnrealIngredientData WithLabelFallback(
	const AssetProvenance::FUnrealIngredientData& InIngredientData,
	const FString& InFallbackLabel)
{
	AssetProvenance::FUnrealIngredientData Data = InIngredientData;
	if (Data.Label.IsEmpty())
	{
		Data.Label = InFallbackLabel;
	}

	return Data;
}

/** @return InIngredientData with InSensitiveCustomData added to its custom data. */
static AssetProvenance::FUnrealIngredientData WithSensitiveCustomData(
	const AssetProvenance::FUnrealIngredientData& InIngredientData, const TMap<FString, FInstancedStruct>& InSensitiveCustomData
	)
{
	AssetProvenance::FUnrealIngredientData Data = InIngredientData;
	Data.CustomData.Append(InSensitiveCustomData);
	return Data;
}

static TSet<FString> GetKeys(const TMap<FString, FInstancedStruct>& InCustomData)
{
	TSet<FString> Keys;
	InCustomData.GetKeys(Keys);
	return Keys;
}
}

namespace UE::ProvenanceC2PA
{
FActionBuilderC2PA::~FActionBuilderC2PA()
{
	if (ReadContext)
	{
		C2paFFI::c2pa_free(ReadContext);
	}
}

TValueOrError<void, AssetProvenance::FAddIngredientError> FActionBuilderC2PA::AddIngredient(
	const TSharedRef<AssetProvenance::ICapturedIngredient>& InCaptured,
	const AssetProvenance::FIngredientArgs& InIngredient)
{
	const AssetProvenance::FUnrealIngredientData Named = ActionBuilderDetail::WithIdFallback(InIngredient.Data);
	const TValueOrError<void, AssetProvenance::FAddIngredientError> IdCheck =
		ActionBuilderDetail::CheckNewId(Named.ID, IngredientIds, History);
	if (IdCheck.HasError())
	{
		return IdCheck;
	}

	if (InCaptured->IsStale())
	{
		// A reference has to point at a version of something that is still current, and this no longer is. @see
		// IDataProvenance::CaptureAsIngredient, which is what should have produced this and reports its own failures.
		UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' was captured as an ingredient, but the asset it was captured from has since moved on, so there is no version of it left to reference.",
			*Named.ID
			);
		return ActionBuilderDetail::MakeFailure(AssetProvenance::EAddIngredientErrorCode::NeedsManifest);
	}

	// Read now and dropped again rather than kept: the archive is taken afresh when the action is recorded, so that a
	// capture going stale in between is still noticed. @see CapturePendingIngredients
	const TArray<uint8> CapturedData = InCaptured->GetExportData();
	const TValueOrError<void, AssetProvenance::FAddIngredientError> CapturedDataCheck =
		ActionBuilderDetail::CheckCapturedData(Named.ID, CapturedData, ReadContext);
	if (CapturedDataCheck.HasError())
	{
		return CapturedDataCheck;
	}

	const TValueOrError<void, AssetProvenance::FAddIngredientError> CustomDataCheck =
		ActionBuilderDetail::CheckCustomData(Named.ID, InIngredient);
	if (CustomDataCheck.HasError())
	{
		return CustomDataCheck;
	}

	IngredientIds.Add(Named.ID);
	PendingIngredients.Add(FPendingIngredientC2PA
	{
		.Source = EIngredientSourceC2PA::CapturedAsset,
		.Captured = InCaptured,
		.Data = ActionBuilderDetail::WithSensitiveCustomData(Named, InIngredient.SensitiveCustomData),
		.SensitiveCustomDataIds = ActionBuilderDetail::GetKeys(InIngredient.SensitiveCustomData)
	});
	return MakeValue();
}

TValueOrError<void, AssetProvenance::FAddIngredientError> FActionBuilderC2PA::AddIngredientFromFile(
	const AssetProvenance::FIngredientFile& InFile,
	const AssetProvenance::FIngredientArgs& InIngredient)
{
	const AssetProvenance::FUnrealIngredientData Named = ActionBuilderDetail::WithIdFallback(InIngredient.Data);
	const TValueOrError<void, AssetProvenance::FAddIngredientError> IdCheck =
		ActionBuilderDetail::CheckNewId(Named.ID, IngredientIds, History);
	if (IdCheck.HasError())
	{
		return IdCheck;
	}

	if (InFile.Format.IsEmpty())
	{
		// The only thing about the file that can be checked before the action is recorded. Its content is not read until
		// then, so nothing here can tell whether the handle will still be open or still hold what the caller meant.
		UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' was named as an ingredient without saying what format its content is in, and the library documents no detection for this path.",
			*Named.ID);
		return ActionBuilderDetail::MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidContent);
	}

	const TValueOrError<void, AssetProvenance::FAddIngredientError> CustomDataCheck =
		ActionBuilderDetail::CheckCustomData(Named.ID, InIngredient);
	if (CustomDataCheck.HasError())
	{
		return CustomDataCheck;
	}

	const AssetProvenance::FUnrealIngredientData Labelled = ActionBuilderDetail::WithLabelFallback(Named, InFile.Name);
	IngredientIds.Add(Named.ID);
	PendingIngredients.Add(FPendingIngredientC2PA
	{
		.Source = EIngredientSourceC2PA::ContentFile,
		.ContentFile = &InFile.Handle,
		.Format = InFile.Format,
		.Data = ActionBuilderDetail::WithSensitiveCustomData(Labelled, InIngredient.SensitiveCustomData),
		.SensitiveCustomDataIds = ActionBuilderDetail::GetKeys(InIngredient.SensitiveCustomData)
	});
	return MakeValue();
}

TValueOrError<void, AssetProvenance::FAddIngredientError> FActionBuilderC2PA::AddExistingIngredient(const FString& InId)
{
	if (InId.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Naming an ingredient the manifest already holds needs the identifier it was recorded under.");
		return ActionBuilderDetail::MakeFailure(AssetProvenance::EAddIngredientErrorCode::InvalidId);
	}

	if (IngredientIds.Contains(InId))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This action already names the ingredient '%ls'.", *InId);
		return ActionBuilderDetail::MakeFailure(AssetProvenance::EAddIngredientErrorCode::DuplicateId);
	}

	// Only what has already been recorded counts. An ingredient named earlier in this same callback has not been recorded
	// yet, and would have been caught as a duplicate above in any case.
	if (!ActionBuilderDetail::HoldsIngredient(History, InId))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The manifest holds no ingredient called '%ls', so this action cannot name one.", *InId);
		return ActionBuilderDetail::MakeFailure(AssetProvenance::EAddIngredientErrorCode::UnknownId);
	}

	// Nothing more to note about it. Naming an ingredient recorded earlier used to force the action down a costlier path,
	// because a restored builder had lost the identifier the caller chose - there is no restore left to lose it.
	IngredientIds.Add(InId);
	return MakeValue();
}

bool CapturePendingIngredients(
	C2paFFI::C2paContext& InContext,
	const FActionBuilderC2PA& InActionBuilder,
	EIngredientRelationshipC2PA InRelationship,
	FManifestHistory& InOutHistory)
{
	static_assert(static_cast<int32>(EIngredientSourceC2PA::Count) == 2,
		"EIngredientSourceC2PA gained a value; say how an ingredient coming from it is captured below.");

	// Built up separately and appended only once everything has succeeded, so a failure part way through leaves the
	// history without any of these rather than holding some of them and no action that names them.
	TArray<FArchivedIngredient> Captured;
	Captured.Reserve(InActionBuilder.GetPendingIngredients().Num());

	for (const FPendingIngredientC2PA& Pending : InActionBuilder.GetPendingIngredients())
	{
		TArray<uint8> Archive;
		switch (Pending.Source)
		{
		case EIngredientSourceC2PA::CapturedAsset:
			// Already an archive, so the library has nothing to do here: what CaptureAsIngredient hands out is the
			// single-ingredient archive describing the version it signed. Read back rather than kept from when the caller
			// named it, so that a capture gone stale since is caught: what it hands over then is nothing at all.
			Archive = Pending.Captured->GetExportData();
			if (Archive.IsEmpty())
			{
				UE_LOGF(LogProvenanceC2PA, Warning, "The asset captured as the ingredient '%ls' has moved on since it was named, so there is no version of it left to reference.",
					*Pending.Data.ID
					);
				return false;
			}
			break;

		case EIngredientSourceC2PA::ContentFile:
			if (!ActionBuilderDetail::MakeArchiveFromContentFile(
				InContext, *Pending.ContentFile, Pending.Format, Pending.Data, Pending.SensitiveCustomDataIds, InRelationship, Archive
				))
			{
				return false;
			}
			break;

		default:
			checkNoEntry();
			return false;
		}

		Captured.Add(HistoryConversionUtils::ToRecorded(Pending.Data, Pending.SensitiveCustomDataIds, MoveTemp(Archive)));
	}

	HistoryRecordUtils::AppendIngredients(InOutHistory, MoveTemp(Captured));
	return true;
}
}

#endif // WITH_C2PA
