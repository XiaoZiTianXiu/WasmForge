// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProcessors/DataAssetProcessor.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Async/Async.h"
#include "DerivedDataRequestOwner.h"
#include "Dom/JsonObject.h"
#include "Engine/DataAsset.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SemanticSearchModule.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::SemanticSearch::Private
{

UClass& FDataAssetProcessor::GetSupportedClass() const
{
	return *UDataAsset::StaticClass();
}

bool FDataAssetProcessor::SupportDerivedClasses() const
{
	return true;
}

TSharedPtr<FJsonObject> FDataAssetProcessor::GetMetadata(const TSharedRef<const FAssetData>& InAsset) const
{
	TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();

	// Record the concrete subtype so semantic search can discriminate by data asset kind
	Metadata->SetStringField(TEXT("Class"), InAsset->AssetClassPath.GetAssetName().ToString());

	// Harvest all AssetRegistrySearchable properties the asset author opted into.
	// AssetImportData is a serialized JSON blob — not human-readable, skip it.
	static const FName AssetImportDataTag(TEXT("AssetImportData"));
	InAsset->TagsAndValues.ForEach([&Metadata](const TPair<FName, FAssetTagValueRef>& Pair)
	{
		if (Pair.Key == AssetImportDataTag)
		{
			return;
		}

		FString Value = FString(Pair.Value.AsString());
		if (!Value.IsEmpty())
		{
			Metadata->SetStringField(Pair.Key.ToString(), MoveTemp(Value));
		}
	});
	return Metadata;
}
	
static int32 LevenshteinDistance(const FString& A, const FString& B)
{
	const int32 M = A.Len(), N = B.Len();
	TArray<int32> Row;
	Row.SetNumUninitialized(N + 1);
	for (int32 j = 0; j <= N; ++j) Row[j] = j;

	for (int32 i = 1; i <= M; ++i)
	{
		int32 Prev = i - 1;
		Row[0] = i;
		for (int32 j = 1; j <= N; ++j)
		{
			const int32 Temp = Row[j];
			Row[j] = A[i-1] == B[j-1]
				? Prev
				: 1 + FMath::Min3(Row[j], Row[j-1], Prev);
			Prev = Temp;
		}
	}
	return Row[N];
}
	
static float LevenshteinSimilarity(const FString& A, const FString& B)
{
	const int32 MaxLen = FMath::Max(A.Len(), B.Len());
	if (MaxLen == 0) return 1.f;
	return 1.f - static_cast<float>(LevenshteinDistance(A, B)) / static_cast<float>(MaxLen);
}

// Json key classification functions

static bool IsPathKey(const FString& Key)
{
	return Key.Len() > 1 && Key[0] == TEXT('/')
		&& Key.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1) != INDEX_NONE;
}

static bool IsNumeralKey(const FString& Key)
{
	return Key.Len() > 0 && Key.IsNumeric();
}

static bool IsHashKey(const FString& Key)
{
	if (Key.Len() < 8) return false;
	for (TCHAR Ch : Key)
	{
		if (!FChar::IsHexDigit(Ch)) return false;
	}
	return true;
}

// Truncation helper function

static void RemoveExcessKeys(const TSharedRef<FJsonObject>& JsonObj, TArray<FString>& Keys, int32 Max)
{
	for (int32 i = Max; i < Keys.Num(); ++i)
	{
		JsonObj->RemoveField(Keys[i]);
	}
}

// ---------- truncation ----------

static TSharedPtr<FJsonValue> TruncateJsonValue(TSharedPtr<FJsonValue> Value, int32 MaxListElements, int32 MaxRedundantObjPairs);

static void TruncateJsonobject(const TSharedRef<FJsonObject>& JsonObj, int32 MaxListElements, int32 MaxRedundantObjPairs)
{
	JsonObj->RemoveField(TEXT("assetBundleData"));

	// Classify all keys in one pass, then cull excess per category.
	TArray<FString> PathKeys, NumeralKeys, HashKeys;
	for (const auto& Pair : JsonObj->Values)
	{
		const FString Key(Pair.Key);
		if (IsPathKey(Key))    PathKeys.Add(Key);
		if (IsNumeralKey(Key)) NumeralKeys.Add(Key);
		if (IsHashKey(Key))    HashKeys.Add(Key);
	}
	RemoveExcessKeys(JsonObj, PathKeys,    /*Max=*/MaxRedundantObjPairs);
	RemoveExcessKeys(JsonObj, NumeralKeys, /*Max=*/MaxRedundantObjPairs);
	RemoveExcessKeys(JsonObj, HashKeys,    /*Max=*/MaxRedundantObjPairs);

	// If all remaining keys are ≥50% Levenshtein-similar to the first, retain only 2.
	constexpr float KeySimilarityThreshold = 0.5f;

	TArray<FString> RemainingKeys;
	RemainingKeys.Reserve(JsonObj->Values.Num());
	for (const auto& Pair : JsonObj->Values)
	{
		RemainingKeys.Add(FString(Pair.Key));
	}

	if (RemainingKeys.Num() > MaxRedundantObjPairs)
	{
		bool bAllSimilar = true;
		for (int32 i = 1; i < RemainingKeys.Num() && bAllSimilar; ++i)
		{
			bAllSimilar = LevenshteinSimilarity(RemainingKeys[0], RemainingKeys[i]) >= KeySimilarityThreshold;
		}
		if (bAllSimilar)
		{
			RemoveExcessKeys(JsonObj, RemainingKeys, MaxRedundantObjPairs);
		}
	}

	for (auto& Pair : JsonObj->Values)
	{
		Pair.Value = TruncateJsonValue(Pair.Value, MaxListElements, MaxRedundantObjPairs);
	}
}

static TSharedPtr<FJsonValue> TruncateJsonValue(TSharedPtr<FJsonValue> Value, int32 MaxListElements, int32 MaxRedundantObjPairs)
{
	if (!Value.IsValid())
	{
		return Value;
	}

	if (Value->Type == EJson::String)
	{
		const FString StrVal = Value->AsString();
		if (StrVal.Len() > 1 && StrVal[0] == TEXT('/'))
		{
			TArray<FString> Segments;
			StrVal.ParseIntoArray(Segments, TEXT("/"), /*bCullEmpty=*/true);
			if (Segments.Num() > 3)
			{
				FString Truncated = TEXT("/") + Segments[0] + TEXT("/") + Segments[1] + TEXT("/.../") + Segments.Last();
				return MakeShared<FJsonValueString>(MoveTemp(Truncated));
			}
		}
		return Value;
	}

	if (Value->Type == EJson::Array)
	{
		TArray<TSharedPtr<FJsonValue>> Elements = Value->AsArray();
		if (Elements.Num() > MaxListElements)
		{
			Elements.SetNum(MaxListElements);
		}
		for (TSharedPtr<FJsonValue>& Elem : Elements)
		{
			Elem = TruncateJsonValue(Elem, MaxListElements, MaxRedundantObjPairs);
		}
		return MakeShared<FJsonValueArray>(MoveTemp(Elements));
	}

	if (Value->Type == EJson::Object)
	{
		if (TSharedPtr<FJsonObject> Child = Value->AsObject())
		{
			TruncateJsonobject(Child.ToSharedRef(), MaxListElements, MaxRedundantObjPairs);
		}
	}

	return Value;
}

void FDataAssetProcessor::GenerateCaptionRequest(
	const TSharedRef<const FAssetData>& InAsset,
	bool bUseSlowPath,
	DerivedData::FRequestOwner& RequestOwner,
	FOnRequestComplete OnRequestComplete) const
{
	if (IsEngineExitRequested())
	{
		OnRequestComplete(false, FCaptionRequest(), FString(), EAssetIndexFailureReason::PreProcessor);
		return;
	}

	// No fast path: asset loading required.
	if (!bUseSlowPath)
	{
		OnRequestComplete(false, FCaptionRequest(), FString(TEXT("DataAsset processor requires slow path")), EAssetIndexFailureReason::PreProcessor);
		return;
	}
	

	// CanLoadAsset performs AR enumeration which is game-thread-only — wrap the completion in a
	// shared ref so both the GT pre-load gate and the worker continuation can invoke it.
	TSharedRef<FOnRequestComplete> SharedOnComplete = MakeShared<FOnRequestComplete>(MoveTemp(OnRequestComplete));

	auto BuildOnWorker = [InAsset, &RequestOwner, SharedOnComplete, Metadata = GetMetadata(InAsset)](TStrongObjectPtr<UDataAsset> Snapshot) mutable
	{
		DerivedData::FRequestBarrier WorkerBarrier(RequestOwner);

		if (!Snapshot)
		{
			UE_LOG(LogSemanticSearch, Warning, TEXT("SlowPath (DataAsset): no live UObject for %s, aborting"),
				*InAsset->GetObjectPathString());
			(*SharedOnComplete)(false, FCaptionRequest(), TEXT("Failed to load DataAsset"), EAssetIndexFailureReason::PreProcessor);
			return;
		}

		constexpr uint64 ReflectionSkipFlags = CPF_Transient | CPF_DuplicateTransient | CPF_Deprecated | CPF_AssetRegistrySearchable;
		TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		{
			FGCScopeGuard GCGuard;
			FJsonObjectConverter::UStructToJsonObject(Snapshot->GetClass(), Snapshot.Get(), JsonObject, /*CheckFlags=*/0, /*SkipFlags=*/ReflectionSkipFlags);
		}

		constexpr int32 MaxArrayElements = 4; // Truncate arrays
		constexpr int32 MaxRedundantObjPairs = 2; // Truncate Object Pairs with similar key/value structure
		TruncateJsonobject(JsonObject, MaxArrayElements, MaxRedundantObjPairs);

		FString JsonString;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&JsonString);
		FJsonSerializer::Serialize(JsonObject, Writer);

		FAssetMedia Media;
		Media.MimeType = TEXT("application/json");
		FTCHARToUTF8 Utf8(*JsonString);
		Media.Data.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

		const int32 JsonBytes = Media.Data.Num();

		FCaptionRequest CaptionRequest;
		CaptionRequest.AssetPath  = InAsset->GetObjectPathString();
		CaptionRequest.AssetType  = InAsset->AssetClassPath.ToString();
		CaptionRequest.Metadata   = MoveTemp(Metadata);
		CaptionRequest.AssetMedia.Add(MoveTemp(Media));
		CaptionRequest.UserPrompt =
		TEXT("Analyze the provided JSON data representing an object's attributes and write a clear, concise description of its functionality—specifically what it does, how it works, and its primary use case\n")
		TEXT("\n")
		TEXT("### Instructions:\n")
		TEXT("1. 'Translate' technical key-value pairs into user-friendly, functional language. Do not just list the attributes; explain what they *mean* in practice.\n")
		TEXT("2. Deduce the object's core purpose based on its constraints, states, and capabilities.\n");

		UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath (DataAsset): serialized %s (%d JSON bytes)"),
			*CaptionRequest.AssetPath, JsonBytes);

		(*SharedOnComplete)(true, MoveTemp(CaptionRequest), FString(), EAssetIndexFailureReason::None);
	};

	auto SnapshotOnGameThread = [this, InAsset, SharedOnComplete, Continuation = MoveTemp(BuildOnWorker)]() mutable
	{
		FString PreLoadError;
		if (!CanLoadAsset(*InAsset, PreLoadError))
		{
			UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath (DataAsset): skipping %s — %s"),
				*InAsset->GetObjectPathString(), *PreLoadError);
			(*SharedOnComplete)(false, FCaptionRequest(),
				PreLoadError.IsEmpty() ? FString(TEXT("Slow path: DataAsset rejected by pre-load check")) : MoveTemp(PreLoadError),
				EAssetIndexFailureReason::PreProcessor);
			return;
		}

		TStrongObjectPtr<UDataAsset> Pinned;
		if (UDataAsset* Original = Cast<UDataAsset>(InAsset->GetAsset()))
		{
			Pinned = TStrongObjectPtr<UDataAsset>(Original);
		}
		else
		{
			UE_LOG(LogSemanticSearch, Warning, TEXT("SlowPath (DataAsset): GetAsset failed or non-UDataAsset for %s"),
				*InAsset->GetObjectPathString());
		}

		AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
			[Continuation = MoveTemp(Continuation), Pinned = MoveTemp(Pinned)]() mutable
			{
				Continuation(MoveTemp(Pinned));
			});
	};

	if (IsInGameThread())
	{
		SnapshotOnGameThread();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(SnapshotOnGameThread));
	}
}

}