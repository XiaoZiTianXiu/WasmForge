// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Build/ParentArchiveUtils.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Signing/ManifestVerificationUtils.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "C2pa/Stream/C2paMemoryStream.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "LogProvenanceC2PA.h"
#include "Memory/MemoryView.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Ingredients/IngredientMetaDataC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::ParentArchiveDetail
{
/** Everything on the builder API reports success as 0 and every failure as -1. */
constexpr int32 SuccessCode = 0;

/** Names the parent's manifest among the builder's resources, for the ingredient JSON to point at. */
constexpr const TCHAR* ParentManifestResourceId = TEXT("parent_manifest");

static FString SerializeJson(const TSharedRef<FJsonObject>& InObject)
{
	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(InObject, Writer);
	return Json;
}

/** @return The bare parent ingredient, ready for whatever else the caller has to say about it. */
static TSharedRef<FJsonObject> MakeParentIngredientObject()
{
	const FString ParentLabel(Keys::Unreal::Ingredients::ParentLabel);

	const TSharedRef<FJsonObject> Ingredient = MakeShared<FJsonObject>();
	Ingredient->SetStringField(TEXT("label"), ParentLabel);
	Ingredient->SetStringField(TEXT("relationship"), FString(Keys::Standard::Ingredients::ParentRelationship));

	const TSharedRef<FJsonObject> MetaData = MakeShared<FJsonObject>();
	MetaData->SetStringField(Keys::Unreal::CustomData::IdMetaDataKey, ParentLabel);
	Ingredient->SetObjectField(TEXT("metadata"), MetaData);

	return Ingredient;
}

/**
 * Writes the one ingredient InBuilder holds out as a single-ingredient archive.
 *
 * @param InBuilder Must hold the parent ingredient, labelled Keys::Unreal::Ingredients::ParentLabel.
 * @param OutArchive Receives the archive. Left untouched on failure.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
static bool WriteIngredientArchive(C2paFFI::FC2paBuilder& InBuilder, TArray<uint8>& OutArchive)
{
	TArray<uint8> Archive;
	TUniquePtr<FC2paMemoryStream> ArchiveStream = FC2paMemoryStream::CreateForWrite(Archive);
	if (!ArchiveStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the parent archive buffer. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// Found by the label the JSON gave it, which only a live builder still answers to.
	const FString ParentLabel(Keys::Unreal::Ingredients::ParentLabel);
	const auto IdUtf8 = StringCast<UTF8CHAR>(*ParentLabel);
	if (C2paFFI::c2pa_builder_write_ingredient_archive(
			&InBuilder, reinterpret_cast<const char*>(IdUtf8.Get()), ArchiveStream->GetStream()) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not write the parent's ingredient archive. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// Released first, because the stream reaches straight into the array that is about to be moved out.
	ArchiveStream.Reset();
	OutArchive = MoveTemp(Archive);
	return true;
}

/**
 * Adds the parent to a builder made for the purpose by reading InContentStream, and writes just that ingredient out.
 *
 * Reading the content is what lets the library find a manifest embedded in it, check it, and describe the content.
 *
 * @param InContext Must verify, so that the embedded manifest is checked as the content is read.
 * @param InIngredientJson The parent ingredient. @see MakeParentIngredientJson
 * @param InFormat The content's media type or extension. Selects the library's handler, and becomes the ingredient's
 * dc:format because the JSON states none.
 * @param InContentStream The content, read from its current position.
 * @param OutArchive Receives the archive. Left untouched on failure.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
static bool WriteParentArchiveFromContent(
	C2paFFI::C2paContext& InContext,
	const FString& InIngredientJson,
	FStringView InFormat,
	C2paFFI::C2paStream& InContentStream,
	TArray<uint8>& OutArchive
	)
{
	C2paFFI::FC2paBuilder* const Builder = C2paFFI::c2pa_builder_from_context(&InContext);
	if (!Builder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA builder to capture the parent. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	const auto IngredientJsonUtf8 = StringCast<UTF8CHAR>(*InIngredientJson);
	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);
	const int32 AddIngredientErrorCode = C2paFFI::c2pa_builder_add_ingredient_from_stream(
		Builder, reinterpret_cast<const char*>(IngredientJsonUtf8.Get()), reinterpret_cast<const char*>(FormatUtf8.Get()), &InContentStream
		);
	if (AddIngredientErrorCode != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not add the parent as an ingredient using the format '%ls'. %ls",
			*Format, *C2paErrorUtils::ConsumeLastError()
			);
		return false;
	}

	return WriteIngredientArchive(*Builder, OutArchive);
}

/**
 * @param InContext The context the builder is created from.
 * @param InIngredient Stated as the definition's only ingredient.
 * @return A builder whose definition states InIngredient as its one ingredient, or null with the reason logged. Free it with c2pa_free.
 */
static C2paFFI::FC2paBuilder* CreateBuilderStatingIngredient(C2paFFI::C2paContext& InContext, const TSharedRef<FJsonObject>& InIngredient)
{
	C2paFFI::FC2paBuilder* const UndefinedBuilder = C2paFFI::c2pa_builder_from_context(&InContext);
	if (!UndefinedBuilder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA builder to capture the parent. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	const TSharedRef<FJsonObject> Definition = MakeShared<FJsonObject>();
	Definition->SetArrayField(TEXT("ingredients"), { MakeShared<FJsonValueObject>(InIngredient) });
	const FString DefinitionJson = SerializeJson(Definition);
	const auto DefinitionJsonUtf8 = StringCast<UTF8CHAR>(*DefinitionJson);

	// c2pa_builder_with_definition consumes the builder it is given, releasing it on failure too, so UndefinedBuilder must
	// never be freed here.
	C2paFFI::FC2paBuilder* const Builder = C2paFFI::c2pa_builder_with_definition(
		UndefinedBuilder, reinterpret_cast<const char*>(DefinitionJsonUtf8.Get())
		);
	if (!Builder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not state the parent in a C2PA builder's definition. %ls", *C2paErrorUtils::ConsumeLastError());
	}

	return Builder;
}

/**
 * Registers InManifest as the resource the parent ingredient's manifest_data names.
 *
 * @param InBuilder The builder whose claim build resolves the resource.
 * @param InManifest The parent's signed manifest store. Read during this call.
 * @return Whether the resource was registered. The reason for a failure is already logged.
 */
static bool RegisterParentManifest(C2paFFI::FC2paBuilder& InBuilder, const TArray<uint8>& InManifest)
{
	const TUniquePtr<FC2paMemoryStream> ManifestStream = FC2paMemoryStream::CreateForRead(InManifest);
	if (!ManifestStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the parent's manifest. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// This is not duplicate data: the library's claim build resolves it and merges the parent's chain of claims into this
	// store, leaving the assertion a hashed URI, which is how the chain of manifests travels.
	const auto ResourceIdUtf8 = StringCast<UTF8CHAR>(ParentManifestResourceId);
	const int32 ErrorCode = C2paFFI::c2pa_builder_add_resource(
		&InBuilder, reinterpret_cast<const char*>(ResourceIdUtf8.Get()), ManifestStream->GetStream()
		);
	if (ErrorCode != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not register the parent's manifest as a builder resource. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/**
 * Writes the parent archive for content whose manifest sits beside it rather than inside it.
 *
 * The ingredient is stated in the builder's definition rather than read from the content. Reading the content lets the
 * library find a manifest embedded in it, and that manifest silently replaces the one manifest_data names: a sidecar for
 * content carrying a manifest of its own would name the content's older version as the parent, losing a link.
 *
 * @param InContext The context to build the archive with.
 * @param InFormat The content's media type, which InReport was produced for. Not recorded in the archive.
 * @param InManifest The signed manifest store that binds to the content.
 * @param InReport InReport is the whole manifest store as ManifestVerificationUtils::ValidateManifestAgainstContent reads it back with c2pa_reader_json. 
 *	That has four top-level fields: active_manifest,  manifests, validation_state, validation_results
 * @param OutArchive Receives the archive. Left untouched on failure.
 * @return Whether OutArchive was filled in. Fails if InReport is missing or says the content does not match. The reason
 * for a failure is already logged.
 */
static bool CaptureWithReport(
	C2paFFI::C2paContext& InContext,
	FStringView InFormat,
	const TArray<uint8>& InManifest,
	const TSharedPtr<FJsonObject>& InReport,
	TArray<uint8>& OutArchive
	)
{
	const TSharedPtr<FJsonObject>* ValidationResults = nullptr;
	if (!InReport || !InReport->TryGetObjectField(TEXT("validation_results"), ValidationResults))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The manifest could not be checked against its content, so the content will not be named as a parent.");
		return false;
	}

	if (!ManifestVerificationUtils::DidDataHashMatch(InReport.ToSharedRef()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The manifest does not bind to the content, so the content will not be named as a parent.");
		return false;
	}

	// TODO UE-400657: The library cannot locate a manifest stored outside the content and reports that as a hash mismatch.
	ManifestVerificationUtils::RemoveManifestLocationMismatch(**ValidationResults, InFormat);

	// The manifest is named as a resource, with what checking it produced: serialization refuses one without the other.
	// No dc:format: it is optional in a v3 ingredient, and callers may pass a file extension, which the field may not hold.
	const TSharedRef<FJsonObject> Ingredient = MakeParentIngredientObject();
	const TSharedRef<FJsonObject> ManifestData = MakeShared<FJsonObject>();
	ManifestData->SetStringField(TEXT("format"), Keys::Standard::ManifestStoreMimeType);
	ManifestData->SetStringField(TEXT("identifier"), ParentManifestResourceId);
	Ingredient->SetObjectField(TEXT("manifest_data"), ManifestData);
	Ingredient->SetObjectField(TEXT("validation_results"), *ValidationResults);

	C2paFFI::FC2paBuilder* const Builder = CreateBuilderStatingIngredient(InContext, Ingredient);
	if (!Builder)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	return RegisterParentManifest(*Builder, InManifest) && WriteIngredientArchive(*Builder, OutArchive);
}
}

namespace UE::ProvenanceC2PA::ParentArchiveUtils
{
FString MakeParentIngredientJson()
{
	return ParentArchiveDetail::SerializeJson(ParentArchiveDetail::MakeParentIngredientObject());
}

bool CaptureFromContentFile(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	TArray<uint8>& OutArchive)
{
	const TUniquePtr<FC2paFileHandleStream> ContentStream = FC2paFileHandleStream::Create(InContentFile);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the imported file in a C2PA stream. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// No validation results to carry: the file holds whatever manifest it has inside itself, so the library finds it
	// while reading the stream and checks it there. Ingredient serialization refuses an ingredient naming an active
	// manifest without saying whether it was checked, and supplying neither is the other legal pairing.
	const FString IngredientJson = MakeParentIngredientJson();
	return ParentArchiveDetail::WriteParentArchiveFromContent(InContext, IngredientJson, InFormat, *ContentStream->GetStream(), OutArchive);
}

bool CaptureWithDetachedManifest(
	C2paFFI::C2paContext& InContext,
	IFileHandle& InContentFile,
	FStringView InFormat,
	TConstArrayView<uint8> InManifest,
	TArray<uint8>& OutArchive
	)
{
	// Checked before anything is built, because a parent we cannot vouch for is not one to be naming, and because the
	// check has to happen while the content still holds the bytes the manifest was signed against.
	if (!InContentFile.Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not seek to the start of the content to check the manifest against it.");
		return false;
	}

	const TArray<uint8> Manifest(InManifest);
	const TSharedPtr<FJsonObject> Report = ManifestVerificationUtils::ValidateManifestAgainstContent(InContentFile, InFormat, Manifest);
	return ParentArchiveDetail::CaptureWithReport(InContext, InFormat, Manifest, Report, OutArchive);
}

bool CaptureWithDetachedManifest(
	C2paFFI::C2paContext& InContext,
	const TArray<uint8>& InContent,
	FStringView InFormat,
	TConstArrayView<uint8> InManifest,
	TArray<uint8>& OutArchive
	)
{
	const TArray<uint8> Manifest(InManifest);
	const TSharedPtr<FJsonObject> Report = ManifestVerificationUtils::ValidateManifestAgainstContent(InContent, InFormat, Manifest);
	return ParentArchiveDetail::CaptureWithReport(InContext, InFormat, Manifest, Report, OutArchive);
}
}

#endif // WITH_C2PA
