// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Store/WorkingStoreUtils.h"

#if WITH_C2PA

#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "C2pa/Stream/C2paMemoryStream.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "EngineVersionUtils.h"
#include "LogProvenanceC2PA.h"
#include "Misc/EngineVersion.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::WorkingStoreDetail
{
/** Everything on the builder API reports success as 0 and every failure as -1. */
constexpr int32 SuccessCode = 0;

/**
 * Names the parent ingredient while the store is being built.
 *
 * Lives only as long as the builder that was given it: archiving writes a manifest store, which has nowhere to keep a
 * label, so a restored builder no longer answers to this one.
 */
constexpr const TCHAR* ParentIngredientLabel = TEXT("parent");

/** @return The definition a captured content file's store starts from, which names the engine and nothing else. */
static FString MakeManifestDefinitionJson(const FEngineIdentitySettings& InEngineIdentity)
{
	// Down to the changelist at least, because a version alone cannot tell two builds of the same release apart and
	// migration has to be able to. The branch is what makes a changelist unambiguous, but it also puts an internal name in
	// a signed manifest, so whether it is disclosed is the project's decision rather than this code's.
	const EVersionComponent LastComponent = InEngineIdentity.bIncludeBranchName ? EVersionComponent::Branch : EVersionComponent::Changelist;

	const TSharedRef<FJsonObject> Generator = MakeShared<FJsonObject>();
	Generator->SetStringField(TEXT("name"), Keys::Unreal::ClaimGeneratorName);
	Generator->SetStringField(TEXT("version"), EngineVersionUtils::GetEngineVersion().ToString(LastComponent));

	// No title and no assertions: this store describes a file on disk, which is not an asset and has nothing recorded
	// about it beyond the bytes it is.
	const TSharedRef<FJsonObject> Definition = MakeShared<FJsonObject>();
	Definition->SetArrayField(TEXT("claim_generator_info"), { MakeShared<FJsonValueObject>(Generator) });

	FString ManifestJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ManifestJson);
	FJsonSerializer::Serialize(Definition, Writer);
	return ManifestJson;
}

/**
 * @return A builder carrying that definition, or null with the reason already logged. Free it with c2pa_free.
 *
 * c2pa_builder_with_definition consumes the builder it is given, releasing it on failure too, so the undefined one must
 * never be freed here.
 */
static C2paFFI::FC2paBuilder* CreateDefinedBuilder(C2paFFI::C2paContext& InContext, const FEngineIdentitySettings& InEngineIdentity)
{
	C2paFFI::FC2paBuilder* const UndefinedBuilder = C2paFFI::c2pa_builder_from_context(&InContext);
	if (!UndefinedBuilder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA builder. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	const FString ManifestJson = MakeManifestDefinitionJson(InEngineIdentity);
	const auto ManifestJsonUtf8 = StringCast<UTF8CHAR>(*ManifestJson);
	C2paFFI::FC2paBuilder* const Builder = C2paFFI::c2pa_builder_with_definition(UndefinedBuilder, reinterpret_cast<const char*>(ManifestJsonUtf8.Get()));
	if (!Builder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not apply the manifest definition to a C2PA builder. %ls", *C2paErrorUtils::ConsumeLastError());
	}

	return Builder;
}

static bool SetEditIntent(C2paFFI::FC2paBuilder& Builder)
{
	if (C2paFFI::c2pa_builder_set_intent(&Builder, C2paFFI::Edit, C2paFFI::Empty) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not set the C2PA builder intent. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/**
 * Applies the Edit intent and names InContentStream as the parent ingredient, which is one step rather than two.
 *
 * Neither half says anything without the other: the intent says the store continues somebody else's provenance, and the
 * ingredient is who.
 *
 * No validation results: content carries whatever manifest it has inside it, so the library checks it while reading the
 * stream rather than being told the outcome. Naming an active manifest without saying whether it was checked is what
 * ingredient serialization refuses, and supplying neither is the other legal pairing.
 *
 * @param InWhat What the content is, for the failure message. Reads as "Could not add <what> as a parent ingredient".
 */
static bool SetContentAsParent(
	C2paFFI::FC2paBuilder& InBuilder,
	C2paFFI::C2paStream& InContentStream,
	FStringView InFormat,
	FStringView InWhat)
{
	if (!SetEditIntent(InBuilder))
	{
		return false;
	}

	const TSharedRef<FJsonObject> Ingredient = MakeShared<FJsonObject>();
	Ingredient->SetStringField(TEXT("label"), ParentIngredientLabel);

	// parentOf says the store being built continues this ingredient's provenance, which is what capturing a file is.
	Ingredient->SetStringField(TEXT("relationship"), FString(Keys::Standard::Ingredients::ParentRelationship));

	FString IngredientJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&IngredientJson);
	FJsonSerializer::Serialize(Ingredient, Writer);

	const auto IngredientJsonUtf8 = StringCast<UTF8CHAR>(*IngredientJson);
	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);
	if (C2paFFI::c2pa_builder_add_ingredient_from_stream(
			&InBuilder,
			reinterpret_cast<const char*>(IngredientJsonUtf8.Get()),
			reinterpret_cast<const char*>(FormatUtf8.Get()),
			&InContentStream) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not add %ls as a parent ingredient using the format '%ls'. %ls",
			*FString(InWhat), *Format, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/** Writes the builder out as a manifest store. */
static bool ArchiveStore(C2paFFI::FC2paBuilder& InBuilder, TArray<uint8>& OutArchive)
{
	TArray<uint8> Archive;
	TUniquePtr<FC2paMemoryStream> ArchiveStream = FC2paMemoryStream::CreateForWrite(Archive);
	if (!ArchiveStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the archive buffer. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	if (C2paFFI::c2pa_builder_to_archive(&InBuilder, ArchiveStream->GetStream()) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not archive the C2PA store. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// Released first, because the stream reaches straight into the array that is about to be moved out.
	ArchiveStream.Reset();
	OutArchive = MoveTemp(Archive);
	return true;
}

/**
 * Opens a reader over InSourceStream, which streams InSource.Bytes, with the manifest taken from wherever InSource says it is.
 *
 * @return The reader, or null with the reason already logged. Free it with c2pa_free.
 */
static C2paFFI::FC2paReader* OpenReader(
	C2paFFI::C2paContext& InContext, const FManifestStoreSourceC2PA& InSource, C2paFFI::C2paStream& InSourceStream
	)
{
	C2paFFI::FC2paReader* const UnboundReader = C2paFFI::c2pa_reader_from_context(&InContext);
	if (!UnboundReader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA reader. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	// Both calls consume the reader they are given, releasing it on failure too, so UnboundReader must never be freed here.
	const auto MediaTypeUtf8 = StringCast<UTF8CHAR>(*InSource.MediaType);
	const char* const MediaType = reinterpret_cast<const char*>(MediaTypeUtf8.Get());
	const TArray<uint8>* const DetachedManifest = InSource.DetachedManifest;
	C2paFFI::FC2paReader* const StreamReader = DetachedManifest
		? C2paFFI::c2pa_reader_with_manifest_data_and_stream(
			UnboundReader, MediaType, &InSourceStream, DetachedManifest->GetData(), static_cast<uintptr_t>(DetachedManifest->Num())
			)
		: C2paFFI::c2pa_reader_with_stream(UnboundReader, MediaType, &InSourceStream);
	if (!StreamReader)
	{
		// Bytes carrying no manifest at all land here as well as bytes carrying a broken one, the library reporting both
		// the same way, which is why how loudly this is worth saying is the source's to decide rather than this call's.
		const FString Failure = FString::Printf(TEXT("Could not read a C2PA manifest store of type '%s' back. %s"),
			*InSource.MediaType, *C2paErrorUtils::ConsumeLastError()
			);
		UE_CLOGF(InSource.bExpectsStore, LogProvenanceC2PA, Warning, "%ls", *Failure);
		UE_CLOGF(!InSource.bExpectsStore, LogProvenanceC2PA, Verbose, "%ls", *Failure);
	}

	return StreamReader;
}

/**
 * Reads InSource back as the JSON a manifest store serializes to.
 *
 * @param InContext Must be one that can open InSource - verification off for an archive, on for a content file.
 * @param OutJson Receives the manifest store as JSON. Left untouched on failure.
 * @return Whether OutJson was filled in. The reason for a failure is already logged.
 */
static bool ReadStoreJson(C2paFFI::C2paContext& InContext, const FManifestStoreSourceC2PA& InSource, FString& OutJson)
{
	const TUniquePtr<FC2paMemoryStream> SourceStream = FC2paMemoryStream::CreateForRead(InSource.Bytes);
	if (!SourceStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the manifest store. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	C2paFFI::FC2paReader* const StreamReader = OpenReader(InContext, InSource, *SourceStream->GetStream());
	if (!StreamReader)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(StreamReader); };

	char* const StoreJson = C2paFFI::c2pa_reader_json(StreamReader);
	if (!StoreJson)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not serialize a C2PA manifest store to JSON. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(StoreJson); };

	OutJson = UTF8_TO_TCHAR(StoreJson);
	return true;
}
}

namespace UE::ProvenanceC2PA::WorkingStoreUtils
{
bool CaptureWorkingStoreFromContentFile(
	C2paFFI::C2paContext& InContext,
	const TArray<uint8>& InContent,
	FStringView InFormat,
	const FEngineIdentitySettings& InEngineIdentity,
	TArray<uint8>& OutArchive)
{
	const TUniquePtr<FC2paMemoryStream> ContentStream = FC2paMemoryStream::CreateForRead(InContent);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the content file. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	C2paFFI::FC2paBuilder* const Builder = WorkingStoreDetail::CreateDefinedBuilder(InContext, InEngineIdentity);
	if (!Builder)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	// No action of any kind afterwards: nothing has been done to the file, and saying otherwise would put a claim into
	// whatever manifest ends up referencing it. One ingredient and no actions is also what makes taking the first
	// ingredient the right thing for whoever records this.
	if (!WorkingStoreDetail::SetContentAsParent(*Builder, *ContentStream->GetStream(), InFormat, TEXT("the content file")))
	{
		return false;
	}

	return WorkingStoreDetail::ArchiveStore(*Builder, OutArchive);
}

bool ReadWorkingStoreJson(C2paFFI::C2paContext& InContext, const TArray<uint8>& InArchive, FString& OutJson)
{
	const FManifestStoreSourceC2PA Source{ .Bytes = InArchive, .MediaType = Keys::Standard::ManifestStoreMimeType, .bVerify = false };
	return WorkingStoreDetail::ReadStoreJson(InContext, Source, OutJson);
}

bool ReadStoreResource(const FManifestStoreSourceC2PA& InSource, FStringView InUri, TArray<uint8>& OutBytes)
{
	if (InSource.Bytes.IsEmpty() || InUri.IsEmpty())
	{
		return false;
	}

	C2paFFI::C2paContext* const Context = InSource.bVerify
		? C2paContextUtils::CreateContext()
		: C2paContextUtils::CreateWorkingStoreReadContext();
	if (!Context)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	const TUniquePtr<FC2paMemoryStream> SourceStream = FC2paMemoryStream::CreateForRead(InSource.Bytes);
	if (!SourceStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the manifest store. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	C2paFFI::FC2paReader* const StreamReader = WorkingStoreDetail::OpenReader(*Context, InSource, *SourceStream->GetStream());
	if (!StreamReader)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(StreamReader); };

	// Written into rather than returned, and grown as the library writes, so nothing has to know the size beforehand.
	TArray<uint8> Bytes;
	const TUniquePtr<FC2paMemoryStream> ResourceStream = FC2paMemoryStream::CreateForWrite(Bytes);
	if (!ResourceStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream to read a resource into. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const FString Uri(InUri);
	const auto UriUtf8 = StringCast<UTF8CHAR>(*Uri);
	// The one call here that reports a length rather than a status, so a failure is negative rather than non-zero.
	if (C2paFFI::c2pa_reader_resource_to_stream(StreamReader, reinterpret_cast<const char*>(UriUtf8.Get()), ResourceStream->GetStream()) < 0)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The manifest names '%ls' but nothing could be read from it. %ls", *Uri, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	OutBytes = MoveTemp(Bytes);
	return true;
}

TSharedPtr<FJsonObject> ReadStore(const FManifestStoreSourceC2PA& InSource)
{
	// Not a failure worth logging: an asset that records nothing simply has no store behind it.
	if (InSource.Bytes.IsEmpty())
	{
		return nullptr;
	}

	C2paFFI::C2paContext* const Context = InSource.bVerify
		? C2paContextUtils::CreateContext()
		: C2paContextUtils::CreateWorkingStoreReadContext();
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	FString StoreJson;
	if (!WorkingStoreDetail::ReadStoreJson(*Context, InSource, StoreJson))
	{
		return nullptr;
	}

	UE_LOGF(LogProvenanceC2PA, Verbose, "C2PA manifest store: %ls", *StoreJson);
	return WorkingStoreJsonUtils::ParseStore(StoreJson);
}
}

#endif // WITH_C2PA
