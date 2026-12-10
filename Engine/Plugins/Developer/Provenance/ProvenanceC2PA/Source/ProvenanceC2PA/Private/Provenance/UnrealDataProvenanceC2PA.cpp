// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/UnrealDataProvenanceC2PA.h"

#include "LogProvenanceC2PA.h"
#include "Provenance/Data/AssetDataSerializationUtils.h"
#include "Provenance/Data/CapturedIngredientC2PA.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"
#include "Provenance/Sensitive/SensitiveItemUtilsC2PA.h"
#include "Provenance/Write/EngineIdentityUpdate.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/C2paFFI.h"
#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Signing/ManifestVerificationUtils.h"
#include "C2pa/Signing/SigningUtils.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AssertionMacros.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Actions/ActionTypeUtilsC2PA.h"
#include "Provenance/Actions/BuiltInActionsC2PA.h"
#include "Provenance/Assertions/UnrealAssetInfoUtils.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Embed/DataHashSigningUtils.h"
#include "Provenance/Build/ManifestFromHistory.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Build/ParentArchiveUtils.h"
#include "Provenance/Interface/IProvenanceEmbedder.h"
#include "Provenance/Sensitive/SensitiveDataPlanningC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Store/WorkingStoreUtils.h"
#include "Provenance/Utils/ByteSizeFormatUtils.h"
#include "Serialization/MemoryWriter.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::SignAndEmbedDetail
{
/**
 * Templated because the two signing calls no longer agree on what a success carries: an export reports nothing, while
 * signing into the asset reports what it cost. Naming the value type at each call site is what keeps the two apart.
 */
template<typename ValueType>
static TValueOrError<ValueType, AssetProvenance::FSignAndEmbedError> MakeFailure(AssetProvenance::ESignAndEmbedErrorCode ErrorCode)
{
	return MakeError(AssetProvenance::FSignAndEmbedError(ErrorCode));
}
}

namespace UE::ProvenanceC2PA::SignToSidecarDetail
{
static TValueOrError<void, AssetProvenance::FSignToSidecarError> MakeFailure(AssetProvenance::ESignToSidecarErrorCode ErrorCode)
{
	return MakeError(AssetProvenance::FSignToSidecarError(ErrorCode));
}
}

namespace UE::ProvenanceC2PA::IngredientCaptureDetail
{
static TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientError> MakeFailure(AssetProvenance::ECaptureAsIngredientErrorCode ErrorCode)
{
	return MakeError(AssetProvenance::FCaptureAsIngredientError(ErrorCode));
}
}

#if WITH_C2PA
namespace UE::ProvenanceC2PA::SignAndEmbedDetail
{
/**
 * How much bigger than the measured payload a second attempt asks for.
 *
 * A retry signs a fresh layout, so its payload is not quite the one that was measured: the offsets it records differ and
 * so does the validation-results text it carries. The margin is what keeps a second underestimate from being possible.
 */
constexpr uint64 RetryMargin = 4 * 1024;

/**
 * How many times a signature will lay the host out before giving up.
 *
 * Two: one attempt from the estimate, and one from what that attempt measured. A third would be measuring the same thing
 * again, since the second asks for a size it has already seen a payload fit into.
 */
constexpr int32 MaxSignAttempts = 2;

/**
 * What the payload costs beyond the manifest and the envelope, which are the two parts that can be measured.
 *
 * The successor's parent archive wraps the manifest in a placeholder claim and an ingredient carrying the report from
 * validating it, and the tagged properties around both cost a little more. None of that is knowable before the manifest
 * exists, so it is the one term still estimated.
 *
 * **Measured rather than reasoned about**, having been wrong both ways already: the wrapper came to 16,290 bytes across
 * two signatures of a texture, holding to within a byte of itself while the manifest between them grew by 161. This is
 * twice that, which is margin rather than precision - underestimating costs a whole second signing pass, and the report
 * puts the real overshoot in the log after every signature for this to be tuned against.
 */
constexpr uint64 PayloadHeadroom = 32 * 1024;

/**
 * What is asked for when the estimate is told to underestimate: smaller than any payload can be, but large enough that a
 * host can still mark the region and find it again, which a pass has to get far enough to do before it can be short.
 */
constexpr uint64 DeliberateUnderestimate = 1024;

static TAutoConsoleVariable<bool> CVarIntentionallyUnderestimatePlaceholderSize(
	TEXT("c2pa.intentionallyUnderestimatePlaceholderSize"),
	false,
	TEXT("Tells the embedder to expect far less provenance data than there will be, forcing the payload to outgrow that figure and the host to be laid "
	  "out a second time around the measured size. Exists because the estimate is meant never to be short, which leaves that path otherwise unreachable.")
	);

enum class ETrySignResult : uint8
{
	/** The host now carries a manifest bound to it, and the working store has rolled forward to continue from it. */
	Success,

	/**
	 * The payload outgrew what the embedder was told to expect. Nothing was written, and the real size is reported.
	 *
	 * A statement about our own estimate rather than about the host or the embedder. How many bytes an embedder sets
	 * aside, and whether the payload even goes inside the asset, is its business - one storing the payload in the cloud
	 * reserves a link's worth whatever we hand it. What is ours is that we said how much there would be, so producing
	 * more than that means asking again, and asking again means signing again against the layout that answer produces.
	 */
	Underestimated,

	/** The host could not be laid out, and the reservation said why. @see FSignAttemptResult::ReserveError. */
	ReserveFailed,

	/** The host could not be written or read back. */
	IoFailed,

	/** Anything else: the manifest could not be built, signed, or checked. */
	Failed,

	Count
};

/**
 * @return How much room to ask the embedder for on the first attempt.
 *
 * What is stored is the successor state, and almost all of that is the archive naming the version just signed - which
 * carries that version's whole manifest. So the manifest dominates the payload, and the placeholder has already fixed its
 * size exactly. The envelope in front of it is measured rather than guessed because its largest part is every custom
 * version registered in the build, which is not a number to put a constant on.
 *
 * Whatever an asset holds - a long chain, a thumbnail, ingredient archives - reaches the payload only by being built into
 * that manifest, so none of it is counted separately here.
 *
 * Only has to be close, and generous rather than tight: coming in short costs a whole second signing pass, while coming
 * in over costs whatever the embedder does with a figure larger than it needed. FSignAndEmbedReport puts the difference
 * in the log after every signature, which is what this is tuned against.
 */
static uint64 EstimateReservation(int64 InManifestSize, int64 InEnvelopeSize)
{
	if (CVarIntentionallyUnderestimatePlaceholderSize.GetValueOnAnyThread())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "c2pa.intentionallyUnderestimatePlaceholderSize is set, so the first attempt will ask for %" UINT64_FMT " bytes and is expected to be short.", DeliberateUnderestimate);
		return DeliberateUnderestimate;
	}

	return static_cast<uint64>(InManifestSize) + static_cast<uint64>(InEnvelopeSize) + PayloadHeadroom;
}

/** Logs what the successor's parent archive ended up holding, which is the only view there is of the chain link just made. */
static void LogSuccessorParent(C2paFFI::C2paContext& InContext, const TArray<uint8>& InArchive)
{
	// Gated, because reading the archive back costs a round trip through the library and nothing but this log wants it.
	if (!UE_LOG_ACTIVE(LogProvenanceC2PA, Verbose))
	{
		return;
	}

	FString StoreJson;
	if (WorkingStoreUtils::ReadWorkingStoreJson(InContext, InArchive, StoreJson))
	{
		UE_LOGF(LogProvenanceC2PA, Verbose, "C2PA parent archive after signing: %ls", *StoreJson);
	}
}

/**
 * Logs what a signature cost, so that the chain's growth per link and the accuracy of the reservation estimate are both
 * on record without having to read anything back.
 *
 * The parent archive is reported against the one it replaces because that difference *is* the growth rate: a link adds
 * one manifest to a store already carrying every manifest below it, so a chain that grew by anything other than roughly
 * one manifest is the symptom of the parent's bytes being carried rather than referenced.
 */
static void LogSignedSizes(
	const AssetProvenance::FSignAndEmbedReport& InReport,
	const TArray<uint8>& InPreviousParentArchive,
	const TArray<uint8>& InSuccessorParentArchive)
{
	using namespace AssetProvenance::ByteSizeFormatUtils;

	const int64 ParentArchiveGrowth = static_cast<int64>(InSuccessorParentArchive.Num()) - static_cast<int64>(InPreviousParentArchive.Num());

	// Never negative: the payload is only written once it has been measured against the reservation and found to fit.
	const uint64 Overshoot = InReport.ReservedSize - InReport.StoredProvenanceSize;

	const FString ManifestSize = FormatByteSize(static_cast<int64>(InReport.SignedManifestSize));
	const FString SuccessorParentSize = FormatByteSize(InSuccessorParentArchive.Num());
	const FString PreviousParentSize = FormatByteSize(InPreviousParentArchive.Num());
	const FString GrowthSize = FormatByteSizeDelta(ParentArchiveGrowth);
	const FString PayloadSize = FormatByteSize(static_cast<int64>(InReport.StoredProvenanceSize));
	const FString ReservedSize = FormatByteSize(static_cast<int64>(InReport.ReservedSize));
	const FString OvershotBySize = FormatByteSize(static_cast<int64>(Overshoot));

	UE_LOGF(LogProvenanceC2PA, Display, "Signed a manifest of %ls. The parent archive the asset carries is now %ls, %ls on the %ls it replaces. The provenance data totals %ls against the %ls reserved, so the estimate overshot by %ls.",
		*ManifestSize, *SuccessorParentSize, *GrowthSize, *PreviousParentSize, *PayloadSize, *ReservedSize, *OvershotBySize
		);
}

/**
 * Checks InManifest against the patched host it was written into.
 *
 * Computing a correct binding and preserving it through being written into the bytes it covers are different things, and
 * this is the only step that can tell them apart. The embedder hands over the patched file rather than the bytes it
 * wrote, which is the whole point: a check fed from the writer's own buffer would pass whether or not the file agrees.
 *
 * @param InPatchedHost Read from the start, so a handle positioned anywhere else has to be rewound first.
 */
static bool VerifyPatchedHost(IFileHandle& InPatchedHost, FStringView InFormat, const TArray<uint8>& InManifest)
{
	const TSharedPtr<FJsonObject> Report = ManifestVerificationUtils::ValidateManifestAgainstContent(InPatchedHost, InFormat, InManifest);
	if (!Report)
	{
		return false;
	}

	if (!ManifestVerificationUtils::DidDataHashMatch(Report.ToSharedRef()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The signed manifest does not match the host it was written into, so the binding did not survive being stored there.");
		return false;
	}

	UE_LOGF(LogProvenanceC2PA, Display, "The signed manifest matches the host it was written into.");
	return true;
}

/**
 * @return What this asset carries once the signature has rolled the chain forward one link.
 *
 * The recorded actions, ingredients and disclosures are all covered by the signature now, so the successor starts
 * without them. Only FProvenanceC2PA_ManifestHistory::CopyRetainedSuccessorInfo carries anything across - which matters
 * because an in-place signature leaves the asset with nothing unsaved, so whatever would otherwise record the path on
 * the next save never runs. A field belongs in FProvenanceC2PA_ManifestMetaData, rather than being added here, if it
 * should keep being carried forward like this.
 */
static FAssetDataC2PA MakeSuccessor(const FAssetDataC2PA& InAssetData, TArray<uint8>&& InParentArchive)
{
	FAssetDataC2PA Successor;
	Successor.ParentIngredientArchive = MoveTemp(InParentArchive);
	FProvenanceC2PA_ManifestHistory::CopyRetainedSuccessorInfo(Successor.History, InAssetData.History);
	return Successor;
}

/**
 * Makes InSuccessor what the asset carries.
 *
 * Every capture taken so far describes the version before the signature, so they all go stale here. An export can roll
 * forward while one is outstanding, because exporting does not require unsigned changes.
 */
static void CommitSuccessor(FAssetDataC2PA& InOutAssetData, TSharedPtr<bool>& InOutCaptureFreshnessFlag, FAssetDataC2PA&& InSuccessor)
{
	InOutAssetData = MoveTemp(InSuccessor);
	if (InOutCaptureFreshnessFlag.IsValid())
	{
		*InOutCaptureFreshnessFlag = false;
		InOutCaptureFreshnessFlag.Reset();
	}
}

/**
 * Captures a file that was just exported with the manifest embedded as the version the asset continues.
 *
 * @param InExportedFile Read in full from the start.
 * @return Whether OutArchive was filled in. The reason for a failure is already logged.
 */
static bool CaptureExportedParent(IFileHandle& InExportedFile, FStringView InFormat, TArray<uint8>& OutArchive)
{
	if (!InExportedFile.Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not seek to the start of the exported file to name it as the asset's parent.");
		return false;
	}

	// A verifying context of its own: the manifest embedded in the export is checked as it is captured.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	return ParentArchiveUtils::CaptureFromContentFile(*Context, InExportedFile, InFormat, OutArchive);
}

/** Everything one signing attempt produced, the verdict on it included. */
struct FSignAttemptResult
{
	/**
	 * How the attempt went, and so which of the fields below mean anything.
	 *
	 * Defaults to Failed rather than Success, so that a result nothing has filled in reads as one that did not happen.
	 */
	ETrySignResult Result = ETrySignResult::Failed;

	/** What the payload actually came to, where Result is Underestimated. Zero otherwise. */
	uint64 RequiredSize = 0;

	/** Which error to report, where Result is ReserveFailed. */
	AssetProvenance::ESignAndEmbedErrorCode ReserveError = AssetProvenance::ESignAndEmbedErrorCode::GenericError;

	//~ Everything below is filled in only where Result is Success.

	/** What the asset should become. */
	FAssetDataC2PA Successor;

	AssetProvenance::FSignAndEmbedReport Report;
};

static AssetProvenance::ESignAndEmbedErrorCode ToErrorCode(const FSignAttemptResult& InAttempt)
{
	static_assert(static_cast<int32>(ETrySignResult::Count) == 5, "ETrySignResult gained a value; handle it below.");
	switch (InAttempt.Result)
	{
	// The one step that reports its own code, because whether the asset could be opened for edit is a distinction worth
	// keeping and laying the host out is the only thing positioned to make it.
	case ETrySignResult::ReserveFailed:
		return InAttempt.ReserveError;
	case ETrySignResult::IoFailed:
		return AssetProvenance::ESignAndEmbedErrorCode::IoError;
	// An estimate that was short even after being measured is as much of a dead end as a failure to sign.
	case ETrySignResult::Underestimated: [[fallthrough]];
	case ETrySignResult::Failed:
		return AssetProvenance::ESignAndEmbedErrorCode::GenericError;
	default:
		checkNoEntry();
		return AssetProvenance::ESignAndEmbedErrorCode::GenericError;
	}
}

/**
 * Lays a host out, binds InBuilder's manifest to it, and stores what the asset becomes in the room it set aside.
 *
 * Everything here needs the host's read handle open, which is what holds these steps together: the binding is computed
 * from the host's bytes, and naming the host as the successor's parent has to read those same bytes before anything
 * rewrites them. Building the manifest happens before this, in the caller.
 *
 * **Nothing about the asset is touched until the signature has succeeded.** The successor is assembled and serialized as
 * a copy, so a failure at any point - including an estimate that turned out short - leaves the asset exactly as it
 * was, and a retry builds the same manifest from the same history. That is what the previous design needed a
 * save-and-restore of the working store around every attempt to achieve.
 *
 * @param InBuilder Must already carry a placeholder, and must not be reused: signing installs the real exclusions and the
 * host's hash on it. @see DataHashSigningUtils::CreateManifestPlaceholder.
 * @param InManifestSize What that placeholder fixed the manifest at.
 * @param InOptions Whose bVerifyAfterSigning decides whether the manifest is checked against the patched host before the
 * embedder is allowed to keep it.
 * @return Everything this attempt produced, its verdict included. @see FSignAttemptResult.
 */
static FSignAttemptResult TrySignAndStore(
	C2paFFI::C2paContext& InContext,
	C2paFFI::FC2paBuilder& InBuilder,
	int64 InManifestSize,
	const FAssetDataC2PA& InAssetData,
	AssetProvenance::IProvenanceEmbedder& InEmbedder,
	uint64 InRequestedSize,
	const AssetProvenance::FSignAndEmbedCustomOptions& InOptions
	)
{
	using namespace AssetProvenance;

	TValueOrError<FHostFileInfo, FSignAndEmbedError> HostOrError = InEmbedder.ReserveProvenanceData(InRequestedSize);
	if (HostOrError.HasError())
	{
		return FSignAttemptResult{ .Result = ETrySignResult::ReserveFailed, .ReserveError = HostOrError.GetError().ErrorCode };
	}

	// A reservation that named no error and produced no usable host is a broken embedder rather than a reason it gave.
	if (!ensure(HostOrError.HasValue()) || !ensure(HostOrError.GetValue().HostBytes))
	{
		return FSignAttemptResult{ .Result = ETrySignResult::IoFailed };
	}

	FHostFileInfo Host = HostOrError.StealValue();
	if (!Host.HostBytes->Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not seek to the start of the host file to bind the manifest to it.");
		return FSignAttemptResult{ .Result = ETrySignResult::IoFailed };
	}

	TArray<uint8> Manifest;
	if (!DataHashSigningUtils::SignAgainstHost(InBuilder, *Host.HostBytes, Host.ExcludeRegions, InManifestSize, Manifest))
	{
		return FSignAttemptResult{ .Result = ETrySignResult::Failed };
	}

	// While the host still holds the bytes the manifest was signed against, which is what naming it as a parent requires.
	TArray<uint8> SuccessorParent;
	if (!ParentArchiveUtils::CaptureWithDetachedManifest(InContext, *Host.HostBytes, Host.Format, Manifest, SuccessorParent))
	{
		return FSignAttemptResult{ .Result = ETrySignResult::Failed };
	}
	LogSuccessorParent(InContext, SuccessorParent);
	FAssetDataC2PA Successor = MakeSuccessor(InAssetData, MoveTemp(SuccessorParent));

	TArray<uint8> Payload;
	FMemoryWriter PayloadWriter(Payload);
	AssetDataSerializationUtils::SaveAssetData(PayloadWriter, Successor);

	// Against what the embedder was told to expect, never against what it set aside. How much of the host it wanted is its
	// own business - one storing the payload in the cloud reserves a link's worth of it whatever this comes to - but the
	// figure it was given is ours, and having produced more than that we have to say so and ask again.
	if (static_cast<uint64>(Payload.Num()) > InRequestedSize)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "We underestimated the size of the payload. We requested %llu but required %d.", InRequestedSize, Payload.Num());
		return FSignAttemptResult{ .Result = ETrySignResult::Underestimated, .RequiredSize = static_cast<uint64>(Payload.Num()) };
	}

	Host.HostBytes.Reset();

	// Set by the check, so that a patch the check turned down is reported as a failed check rather than as a write that
	// failed. The embedder's own failures are the only other way the patch comes back false.
	bool bCheckRejectedPatch = false;
	const auto IsPatchAcceptable = [&InOptions, &Host, &Manifest, &bCheckRejectedPatch](IFileHandle& InPatchedHost)
	{
		if (!InOptions.bVerifyAfterSigning)
		{
			return true;
		}

		const bool bMatches = VerifyPatchedHost(InPatchedHost, Host.Format, Manifest);
		bCheckRejectedPatch = !bMatches;
		return bMatches;
	};
	if (!InEmbedder.PatchProvenanceData(Payload, IsPatchAcceptable))
	{
		// Why the embedder refused is not ours to guess at. We kept to the size we promised, so whatever went wrong there
		// is its own and asking for a different size would not address it.
		return FSignAttemptResult{ .Result = bCheckRejectedPatch ? ETrySignResult::Failed : ETrySignResult::IoFailed };
	}

	// Logged only on success, so that a pass which came in short reports the size it needed rather than an overshoot it never
	// had. That pass logs its own warning before the retry.
	const FSignAndEmbedReport Report
	{
		.SignedManifestSize = static_cast<uint64>(Manifest.Num()),
		.StoredProvenanceSize = static_cast<uint64>(Payload.Num()),
		.ReservedSize = Host.ReservedSize
	};
	LogSignedSizes(Report, InAssetData.ParentIngredientArchive, Successor.ParentIngredientArchive);

	return FSignAttemptResult
	{
		.Result = ETrySignResult::Success,
		.Successor = MoveTemp(Successor),
		.Report = Report
	};
}

/**
 * Signs the asset, laying the host out a second time where the first pass produced more data than it said it would.
 *
 * **Each pass builds its own manifest**, because a placeholder cannot be taken twice from one builder and signing
 * installs the first layout's exclusions and hash on it - so an attempt's builder describes that attempt's layout and no
 * other. Rebuilding is cheap next to what is being retried, and it is what makes a second pass describe what it signs.
 *
 * A pass that came in short has written nothing and left the asset alone, so the only state carried between them is how big
 * the payload turned out to be.
 *
 * @return What the pass that stopped the loop produced, its verdict included. @see FSignAttemptResult.
 */
static FSignAttemptResult TrySignAndStoreWithRetry(
	C2paFFI::C2paContext& InContext,
	const FAssetDataC2PA& InAssetData,
	AssetProvenance::IProvenanceEmbedder& InEmbedder,
	const FEngineIdentitySettings& InEngineIdentity,
	const FProvenanceThumbnailSettings& InThumbnailSettings,
	const AssetProvenance::FSignAndEmbedCustomOptions& InOptions,
	const FSensitiveDataPlanC2PA& InSensitiveData
	)
{
	// Measured once: the envelope is a property of this build rather than of what is being signed, so it is the same
	// however many passes it takes.
	const int64 EnvelopeSize = AssetDataSerializationUtils::GetEnvelopeSize();

	FSignAttemptResult Attempt{};
	for (int32 AttemptIndex = 0; AttemptIndex < MaxSignAttempts; ++AttemptIndex)
	{
		C2paFFI::FC2paBuilder* const Builder = ManifestFromHistory::BuildManifest(
			InContext, InAssetData.History, InAssetData.ParentIngredientArchive, InEngineIdentity, InThumbnailSettings, InSensitiveData
			);
		if (!Builder)
		{
			return FSignAttemptResult{ .Result = ETrySignResult::Failed };
		}
		ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

		// Before the placeholder, which fixes the manifest's size.
		const bool bAddConvertedAction = EnumHasAnyFlags(InOptions.Flags, AssetProvenance::ESignAndEmbedCustomFlags::AddConvertedAction);
		if (bAddConvertedAction && !BuiltInActions::AddConvertedAction(*Builder))
		{
			return FSignAttemptResult{ .Result = ETrySignResult::Failed };
		}

		// Before the host is laid out, because the region set aside for the manifest can only be excluded from the
		// manifest's own hash if its size is settled first - and because that size is most of what has to be reserved.
		const int64 ManifestSize = DataHashSigningUtils::CreateManifestPlaceholder(*Builder);
		if (ManifestSize <= 0)
		{
			return FSignAttemptResult{ .Result = ETrySignResult::Failed };
		}

		// The first pass estimates. A second one knows what the first measured, and asks for that plus a margin.
		const uint64 RequestedSize = AttemptIndex == 0
			? EstimateReservation(ManifestSize, EnvelopeSize)
			: Attempt.RequiredSize + RetryMargin;

		Attempt = TrySignAndStore(InContext, *Builder, ManifestSize, InAssetData, InEmbedder, RequestedSize, InOptions);
		if (Attempt.Result != ETrySignResult::Underestimated)
		{
			return Attempt;
		}

		// Warned rather than logged, because the estimate is meant never to be short. Only where another pass follows: on
		// the last one there is nothing left to lay out again.
		if (AttemptIndex + 1 < MaxSignAttempts)
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "The embedder was told to expect %" UINT64_FMT " bytes of provenance data where it came to %" UINT64_FMT ", so it is being asked again around the measured size.",
				RequestedSize, Attempt.RequiredSize
				);
		}
	}

	// Every pass underestimated, which is meant to be impossible. The last one's RequiredSize goes back with it, being the
	// closest thing there is to a diagnosis.
	return Attempt;
}
}

namespace UE::ProvenanceC2PA::SensitivePlanDetail
{
/** @return InError as ErrorCodeType, the error code of a signing call. Every signing call's code names these the same. */
template<typename ErrorCodeType>
static ErrorCodeType ToErrorCode(ESensitiveDataPlanErrorC2PA InError)
{
	static_assert(static_cast<int32>(ESensitiveDataPlanErrorC2PA::Count) == 4, "ESensitiveDataPlanErrorC2PA gained a value; handle it below.");
	switch (InError)
	{
	case ESensitiveDataPlanErrorC2PA::NotStorable: return ErrorCodeType::SensitiveDataNotStorable;
	case ESensitiveDataPlanErrorC2PA::Stale: return ErrorCodeType::SensitiveDataStale;
	case ESensitiveDataPlanErrorC2PA::RecordMissing: return ErrorCodeType::SensitiveDataRecordMissing;
	case ESensitiveDataPlanErrorC2PA::GenericError: return ErrorCodeType::GenericError;
	default: checkNoEntry(); return ErrorCodeType::GenericError;
	}
}

/** SensitiveDataPlanning::MakePlan, with the error as the calling signing function's ErrorCodeType. */
template<typename ErrorCodeType>
static TValueOrError<FSensitiveDataPlanC2PA, ErrorCodeType> MakePlan(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	const AssetProvenance::FSensitiveDataPolicy& InPolicy
	)
{
	TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> Plan = SensitiveDataPlanning::MakePlan(InHistory, InSettings, InPolicy);
	if (Plan.HasError())
	{
		return MakeError(ToErrorCode<ErrorCodeType>(Plan.GetError()));
	}

	return MakeValue(Plan.StealValue());
}
}
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA
{
FUnrealDataProvenanceC2PA::FUnrealDataProvenanceC2PA(
	FAssetDataC2PA InAssetData,
	TAttribute<FSigningSettingsC2PA> InSigningSettings,
	TAttribute<FEngineIdentitySettings> InEngineIdentitySettings,
	TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings,
	TAttribute<AssetProvenance::FSensitiveDataSettings> InSensitiveDataSettings)
	: AssetData(MoveTemp(InAssetData))
	, SigningSettings(MoveTemp(InSigningSettings))
	, EngineIdentitySettings(MoveTemp(InEngineIdentitySettings))
	, ThumbnailSettings(MoveTemp(InThumbnailSettings))
	, SensitiveDataSettings(MoveTemp(InSensitiveDataSettings))
	, ManifestReader(AssetData, EngineIdentitySettings)
	, UserActionBuilder(AssetData, ThumbnailSettings, CaptureFreshnessFlag)
{
	// Before the caller can reach the builder, so an upgrade is recorded ahead of whatever is recorded next rather than
	// after it. This is the one place a stored history is loaded into something that can add to it.
	EngineIdentityUpdate::ReconcileWithRunningEngine(AssetData.History);
}

FUnrealDataProvenanceC2PA::~FUnrealDataProvenanceC2PA()
{
	// Fail-safe: a capture may outlive this object, and once it does, nothing here can vouch for it staying fresh.
	if (CaptureFreshnessFlag.IsValid())
	{
		*CaptureFreshnessFlag = false;
	}
}

const AssetProvenance::IProvenanceReader& FUnrealDataProvenanceC2PA::Read() const
{
	return ManifestReader;
}

AssetProvenance::IManifestBuilder& FUnrealDataProvenanceC2PA::EditWorkingManifest()
{
	return UserActionBuilder;
}

void FUnrealDataProvenanceC2PA::Save(FArchive& OutProvenanceArchive)
{
	AssetDataSerializationUtils::SaveAssetData(OutProvenanceArchive, AssetData);
}

TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientError> FUnrealDataProvenanceC2PA::CaptureAsIngredient()
{
	// Nothing signed yet, so there is no version of this asset to point at and nothing signing could produce one from.
	// Distinct from having unsigned changes, which signing would clear.
	if (AssetData.ParentIngredientArchive.IsEmpty())
	{
		return IngredientCaptureDetail::MakeFailure(AssetProvenance::ECaptureAsIngredientErrorCode::NeedsManifest);
	}

	// What the parent archive describes is *this* asset only once a signature has put it there. Before that it describes
	// whatever was imported, and handing that over would tell the consumer it is composed of the original file rather than
	// of Unreal's converted version of it.
	if (HasUnsignedChanges())
	{
		return IngredientCaptureDetail::MakeFailure(AssetProvenance::ECaptureAsIngredientErrorCode::NeedsManifest);
	}

	// Shared with every capture taken before the next action is appended: they all describe this same fixed version, so
	// they all go stale together.
	if (!CaptureFreshnessFlag.IsValid())
	{
		CaptureFreshnessFlag = MakeShared<bool>(true);
	}

	return MakeValue(
		MakeShared<FCapturedIngredientC2PA>(AssetData.ParentIngredientArchive, TWeakPtr<bool>(CaptureFreshnessFlag))
		);
}

bool FUnrealDataProvenanceC2PA::HasUnsignedChanges() const
{
	// A question about recorded data rather than one inferred from the shape of a store, which is the single largest thing
	// this design buys. It needs no library, no round trip, and has no case it cannot answer - where the previous version
	// had to treat anything it failed to parse as an edit, and could not tell a user's action from one the library had
	// generated without knowing which names those were.
	//
	// The asset information and the thumbnail are deliberately not consulted: both are recorded on every save, and
	// counting either would leave every asset always demanding a signature.
	//
	// An engine upgrade is left out for the same reason. It is recorded, and the next manifest states it, but nothing
	// about the asset changed - counting it would have a whole project demand a signature after a sync, and refuse to
	// hand any of its assets over as an ingredient until it got one.
	static_assert(static_cast<int32>(ERecordedActionType::Count) == 8,
		"ERecordedActionType gained a value; say whether recording it means the asset has changed.");

	return AssetData.History.Actions.ContainsByPredicate([](const FRecordedAction& InAction)
	{
		return InAction.Type != ERecordedActionType::EngineVersionChanged;
	});
}

bool FUnrealDataProvenanceC2PA::HasSensitiveInfo() const
{
	return SensitiveItemUtils::HasSensitive(AssetData.History, SensitiveDataSettings.Get());
}

AssetProvenance::FSensitiveDataCollection FUnrealDataProvenanceC2PA::CollectSensitiveInfo(
	AssetProvenance::ISensitiveDataCollector& InCollector, const AssetProvenance::ISensitivityAnalyzer* InAnalyzer
	) const
{
	return SensitiveItemUtils::Collect(AssetData.History, SensitiveDataSettings.Get(), InCollector, InAnalyzer);
}

TValueOrError<void, AssetProvenance::FSignAndEmbedError> FUnrealDataProvenanceC2PA::SignAndEmbedTo(
	IFileHandle& InSourceFile,
	IFileHandle& InDestinationFile,
	FStringView InFormat,
	const AssetProvenance::FSensitiveDataPolicy& InSensitiveData,
	const AssetProvenance::FSignAndEmbedToOptions& InOptions
	)
{
	using namespace AssetProvenance;

	// An asset that has recorded nothing and continues nothing has no provenance to export.
	if (AssetData.History.Actions.IsEmpty() && AssetData.ParentIngredientArchive.IsEmpty())
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::NoProvenance);
	}

#if WITH_C2PA
	const TValueOrError<FSensitiveDataPlanC2PA, ESignAndEmbedErrorCode> SensitiveData = SensitivePlanDetail::MakePlan<ESignAndEmbedErrorCode>(
		AssetData.History, SensitiveDataSettings.Get(), InSensitiveData
		);
	if (SensitiveData.HasError())
	{
		return SignAndEmbedDetail::MakeFailure<void>(SensitiveData.GetError());
	}

	// A non-verifying context, because building reads the archives this asset holds, and an archive is bound to an empty
	// asset and signed with a generated certificate - verifying it fails the read itself.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateWorkingStoreReadContext();
	if (!Context)
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	C2paFFI::FC2paBuilder* const Builder = ManifestFromHistory::BuildManifest(
		*Context,
		AssetData.History,
		AssetData.ParentIngredientArchive,
		EngineIdentitySettings.Get(),
		ThumbnailSettings.Get(),
		SensitiveData.GetValue()
		);
	if (!Builder)
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	// Recorded here rather than when the working store was captured, because the conversion is this export: the store
	// describes the asset as Unreal holds it, and only now is it being written out as something else. A manifest that
	// left this out would read as saying the exported bytes are the imported ones, so a failure fails the export.
	const bool bAddConvertedAction = EnumHasAnyFlags(InOptions.Flags, AssetProvenance::ESignManifestFlags::AddConvertedAction);
	if (bAddConvertedAction && !BuiltInActions::AddConvertedAction(*Builder))
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}

	// Built from the settings as they are right now, so that fixing a bad certificate path takes effect on the next export.
	C2paFFI::FC2paSigner* const Signer = SigningUtils::CreateSigner(SigningSettings.Get());
	if (!Signer)
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::SigningNotConfigured);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Signer); };

	// The conversion above went onto the builder alone: the history only changes by rolling forward below.
	if (!SigningUtils::SignAndEmbed(*Builder, *Signer, InFormat, InSourceFile, InDestinationFile))
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}

	if (!EnumHasAnyFlags(InOptions.Flags, AssetProvenance::ESignManifestFlags::RollForward))
	{
		return MakeValue();
	}

	TArray<uint8> SuccessorParent;
	if (!SignAndEmbedDetail::CaptureExportedParent(InDestinationFile, InFormat, SuccessorParent))
	{
		return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}

	FAssetDataC2PA Successor = SignAndEmbedDetail::MakeSuccessor(AssetData, MoveTemp(SuccessorParent));
	SignAndEmbedDetail::CommitSuccessor(AssetData, CaptureFreshnessFlag, MoveTemp(Successor));
	return MakeValue();
#else
	// The asset carries provenance, so it was recorded by a build that had the library. This one cannot sign it.
	return SignAndEmbedDetail::MakeFailure<void>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
#endif
}

TValueOrError<void, AssetProvenance::FSignToSidecarError> FUnrealDataProvenanceC2PA::SignToSidecar(
	IFileHandle& InContentFile,
	IFileHandle& OutSidecarFile,
	FStringView InFormat,
	const AssetProvenance::FSensitiveDataPolicy& InSensitiveData,
	const AssetProvenance::FSignToSidecarOptions& InOptions
	)
{
	using namespace AssetProvenance;

	if (AssetData.History.Actions.IsEmpty() && AssetData.ParentIngredientArchive.IsEmpty())
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::NoProvenance);
	}

#if WITH_C2PA
	// Before the signer, which nothing frees until the context takes it over.
	const TValueOrError<FSensitiveDataPlanC2PA, ESignToSidecarErrorCode> SensitiveData = SensitivePlanDetail::MakePlan<ESignToSidecarErrorCode>(
		AssetData.History, SensitiveDataSettings.Get(), InSensitiveData
		);
	if (SensitiveData.HasError())
	{
		return SignToSidecarDetail::MakeFailure(SensitiveData.GetError());
	}

	C2paFFI::FC2paSigner* const Signer = SigningUtils::CreateSigner(SigningSettings.Get());
	if (!Signer)
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::SigningNotConfigured);
	}

	// Takes over the signer, on failure as well. Signing a detached manifest takes the signer from the builder's context.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateSigningContext(Signer);
	if (!Context)
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	C2paFFI::FC2paBuilder* const Builder = ManifestFromHistory::BuildManifest(
		*Context,
		AssetData.History,
		AssetData.ParentIngredientArchive,
		EngineIdentitySettings.Get(),
		ThumbnailSettings.Get(),
		SensitiveData.GetValue()
		);
	if (!Builder)
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Builder); };

	const bool bAddConvertedAction = EnumHasAnyFlags(InOptions.Flags, ESignManifestFlags::AddConvertedAction);
	if (bAddConvertedAction && !BuiltInActions::AddConvertedAction(*Builder))
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
	}

	TArray<uint8> Manifest;
	if (!DataHashSigningUtils::SignDetached(*Builder, InContentFile, InFormat, Manifest))
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
	}

	// Captured before the sidecar is written, so a failure leaves both the sidecar and the asset untouched.
	const bool bRollForward = EnumHasAnyFlags(InOptions.Flags, ESignManifestFlags::RollForward);
	TArray<uint8> SuccessorParent;
	if (bRollForward && !ParentArchiveUtils::CaptureWithDetachedManifest(*Context, InContentFile, InFormat, Manifest, SuccessorParent))
	{
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
	}

	if (!OutSidecarFile.Write(Manifest.GetData(), Manifest.Num()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not write the signed manifest to the sidecar file.");
		return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::IoError);
	}

	if (bRollForward)
	{
		FAssetDataC2PA Successor = SignAndEmbedDetail::MakeSuccessor(AssetData, MoveTemp(SuccessorParent));
		SignAndEmbedDetail::CommitSuccessor(AssetData, CaptureFreshnessFlag, MoveTemp(Successor));
	}

	return MakeValue();
#else
	// The asset carries provenance, so it was recorded by a build that had the library. This one cannot sign it.
	return SignToSidecarDetail::MakeFailure(ESignToSidecarErrorCode::GenericError);
#endif
}

TValueOrError<AssetProvenance::FSignAndEmbedReport, AssetProvenance::FSignAndEmbedError> FUnrealDataProvenanceC2PA::SignAndEmbedCustom(
	AssetProvenance::IProvenanceEmbedder& InEmbedder,
	const AssetProvenance::FSensitiveDataPolicy& InSensitiveData,
	const AssetProvenance::FSignAndEmbedCustomOptions& InOptions
	)
{
	using namespace AssetProvenance;

#if WITH_C2PA
	// Nothing recorded means a new manifest would say nothing and cost a signature to say it. Asking the same question as
	// ingredient capture keeps the two from ever disagreeing about whether anything happened.
	if (!HasUnsignedChanges())
	{
		return SignAndEmbedDetail::MakeFailure<AssetProvenance::FSignAndEmbedReport>(AssetProvenance::ESignAndEmbedErrorCode::NothingToSign);
	}

	// Made once for every attempt below, so a retry builds the same manifest. Before the signer, which nothing frees until
	// the context takes it over.
	const TValueOrError<FSensitiveDataPlanC2PA, ESignAndEmbedErrorCode> SensitiveData = SensitivePlanDetail::MakePlan<ESignAndEmbedErrorCode>(
		AssetData.History, SensitiveDataSettings.Get(), InSensitiveData
		);
	if (SensitiveData.HasError())
	{
		return SignAndEmbedDetail::MakeFailure<FSignAndEmbedReport>(SensitiveData.GetError());
	}

	// Built from the settings as they are right now, so that fixing a bad certificate path takes effect on the next attempt.
	C2paFFI::FC2paSigner* const Signer = SigningUtils::CreateSigner(SigningSettings.Get());
	if (!Signer)
	{
		return SignAndEmbedDetail::MakeFailure<AssetProvenance::FSignAndEmbedReport>(AssetProvenance::ESignAndEmbedErrorCode::SigningNotConfigured);
	}

	// The signer is taken over here, on failure as well, so it must not be freed below. Signing against a host goes through
	// the builder's context rather than taking a signer of its own.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateSigningContext(Signer);
	if (!Context)
	{
		return SignAndEmbedDetail::MakeFailure<AssetProvenance::FSignAndEmbedReport>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	const FEngineIdentitySettings EngineIdentity = EngineIdentitySettings.Get();
	const FProvenanceThumbnailSettings Thumbnails = ThumbnailSettings.Get();
	SignAndEmbedDetail::FSignAttemptResult Attempt = SignAndEmbedDetail::TrySignAndStoreWithRetry(
		*Context, AssetData, InEmbedder, EngineIdentity, Thumbnails, InOptions, SensitiveData.GetValue()
		);
	if (Attempt.Result != SignAndEmbedDetail::ETrySignResult::Success)
	{
		// A reservation was laid out before anything could know whether this would work, so there may be one outstanding
		// that nothing describes. Nothing reached the host: the embedder only lets a patch through once it has been checked.
		InEmbedder.AbandonReservation();
		return SignAndEmbedDetail::MakeFailure<AssetProvenance::FSignAndEmbedReport>(SignAndEmbedDetail::ToErrorCode(Attempt));
	}

	// Committed only now that the host holds a manifest bound to it and the check on that has passed. Everything recorded
	// is covered by the signature, so the history is spent and what remains is the version it just became.
	SignAndEmbedDetail::CommitSuccessor(AssetData, CaptureFreshnessFlag, MoveTemp(Attempt.Successor));
	return MakeValue(Attempt.Report);
#else
	return SignAndEmbedDetail::MakeFailure<AssetProvenance::FSignAndEmbedReport>(AssetProvenance::ESignAndEmbedErrorCode::GenericError);
#endif
}
}
