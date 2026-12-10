// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardDoc.h"

#include "UnrealCanvasClientModule.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardDoc"

namespace
{
	/** Enough of the report to act on; the rest would only pad a log line. */
	constexpr int32 MaxReportedCollisions = 8;
}

FUnrealCanvasBoardDoc::FUnrealCanvasBoardDoc(TSharedRef<IUnrealCanvasBoardContainer> InContainer)
	: Container(MoveTemp(InContainer))
{
}

void FUnrealCanvasBoardDoc::FindUnrepresentableFields(const FString& Json, TArray<FString>& OutPaths)
{
	// One frame per open object or array, so a collision can be reported at its path rather than as
	// a bare field name -- "Normal" alone is not actionable in a 10 MB document.
	struct FFrame
	{
		FString Path;
		bool bIsObject = false;
		int32 NextIndex = 0;
		TMap<FString, FString> SeenFields;
	};

	TArray<FFrame> Stack;
	Stack.Push(FFrame{});

	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);

	// Returns the path for the value about to be read, and records its field name against the
	// enclosing object.
	auto Enter = [&Stack, &Reader, &OutPaths]() -> FString
	{
		// The sentinel frame stands for "outside the document", so the root value itself has no name
		// and no index -- everything below it is named relative to an empty path.
		if (Stack.Num() == 1)
		{
			return FString();
		}

		FFrame& Top = Stack.Top();
		if (!Top.bIsObject)
		{
			return FString::Printf(TEXT("%s/%d"), *Top.Path, Top.NextIndex++);
		}

		const FString Field = Reader->GetIdentifier();

		// Find, not Contains-then-Add: TMap<FString> matches case-insensitively, which is the very
		// behaviour that loses the field, so asking the map whether it has seen this name IS the
		// test. A hit returns the earlier spelling, and the two spellings differing is the damage.
		if (const FString* Previous = Top.SeenFields.Find(Field))
		{
			OutPaths.Add(Previous->Equals(Field, ESearchCase::CaseSensitive)
				? FString::Printf(TEXT("%s/%s: duplicated"), *Top.Path, *Field)
				: FString::Printf(TEXT("%s/%s: collides with '%s'"), *Top.Path, *Field, **Previous));
		}
		else
		{
			Top.SeenFields.Add(Field, Field);
		}

		return FString::Printf(TEXT("%s/%s"), *Top.Path, *Field);
	};

	EJsonNotation Notation;
	while (Reader->ReadNext(Notation))
	{
		switch (Notation)
		{
		case EJsonNotation::ObjectStart:
			Stack.Push(FFrame{Enter(), /*bIsObject*/ true});
			break;

		case EJsonNotation::ArrayStart:
			Stack.Push(FFrame{Enter(), /*bIsObject*/ false});
			break;

		case EJsonNotation::ObjectEnd:
		case EJsonNotation::ArrayEnd:
			if (Stack.Num() > 1)
			{
				Stack.Pop();
			}
			break;

		case EJsonNotation::Error:
			// Not this function's business to report: Load's own parse produces the message, with the
			// reader's line and column.
			return;

		default:
			Enter();
			break;
		}
	}
}

bool FUnrealCanvasBoardDoc::Load(FText& OutError)
{
	FString Json;
	if (!Container->ReadDocument(Json, OutError))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Parsed;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Parsed) || !Parsed.IsValid())
	{
		OutError = FText::Format(
			LOCTEXT("ParseFailed", "Canvas '{0}' is not valid JSON: {1}"),
			FText::FromString(Container->GetCanvasId()),
			FText::FromString(Reader->GetErrorMessage()));
		return false;
	}

	Root = MoveTemp(Parsed);
	bDirty = false;
	LossyLoadReason = FText::GetEmpty();

	// Run this against the text, not the object above: the fields it looks for are already gone from
	// the object. A canvas that trips it still opens -- being able to look at it is worth having --
	// but it opens read-only, because the alternative is a save that quietly deletes a field.
	TArray<FString> Collisions;
	FindUnrepresentableFields(Json, Collisions);
	if (Collisions.Num() > 0)
	{
		TArray<FString> Reported(Collisions);
		Reported.SetNum(FMath::Min(Reported.Num(), MaxReportedCollisions));

		LossyLoadReason = FText::Format(
			LOCTEXT("LossyLoad", "'{0}' has {1} field(s) that differ only by capitalisation, which this editor's JSON reader cannot tell apart. It is open read-only so that saving cannot drop them:\n{2}{3}"),
			FText::FromString(Container->GetDisplayName()),
			FText::AsNumber(Collisions.Num()),
			FText::FromString(FString::Join(Reported, TEXT("\n"))),
			Collisions.Num() > Reported.Num()
				? FText::Format(LOCTEXT("LossyLoadMore", "\n(and {0} more)"), FText::AsNumber(Collisions.Num() - Reported.Num()))
				: FText::GetEmpty());

		UE_LOGF(LogUnrealCanvasClient, Warning, "[UnrealCanvasClient] %ls", *LossyLoadReason.ToString());
	}

	UE_LOGF(LogUnrealCanvasClient, Log, "[UnrealCanvasClient] Loaded canvas '%ls'.", *Container->GetCanvasId());
	return true;
}

void FUnrealCanvasBoardDoc::Save(FOnSaveComplete OnDone)
{
	if (!Root.IsValid())
	{
		OnDone(false, LOCTEXT("SaveUnloaded", "Cannot save a canvas that has not been loaded."));
		return;
	}

	// Refusing is the whole point of detecting it. Writing what we hold would be a valid document that
	// the web UI opens happily with a field missing, which is the failure mode nobody catches.
	if (!CanSave())
	{
		OnDone(false, LossyLoadReason);
		return;
	}

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Json);

	if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
	{
		OnDone(false, FText::Format(
			LOCTEXT("SerializeFailed", "Could not serialise canvas '{0}'."),
			FText::FromString(Container->GetCanvasId())));
		return;
	}

	Container->WriteDocument(Json,
		[this, Alive = TWeakPtr<FUnrealCanvasBoardDocLifetime>(Lifetime), SerialAtDispatch = EditSerial, OnDone = MoveTemp(OnDone)]
		(bool bSuccess, const FText& Error)
		{
			// `this` is only touched behind the token: the tab that started an HTTP save can be closed
			// before it lands, and the completion still has to report to whoever asked.
			if (bSuccess && Alive.IsValid() && EditSerial == SerialAtDispatch)
			{
				bDirty = false;
			}

			OnDone(bSuccess, Error);
		});
}

TSharedPtr<FJsonObject> FUnrealCanvasBoardDoc::FindNodeById(const FString& NodeId) const
{
	if (!Root.IsValid() || NodeId.IsEmpty())
	{
		return nullptr;
	}

	const TArray<TSharedPtr<FJsonValue>>* NodeArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("nodes"), NodeArray) || !NodeArray)
	{
		return nullptr;
	}

	for (const TSharedPtr<FJsonValue>& Value : *NodeArray)
	{
		const TSharedPtr<FJsonObject>* NodeObject = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(NodeObject) || !NodeObject)
		{
			continue;
		}

		FString Id;
		// Case-sensitive on purpose: node ids are opaque handles minted by the web UI, and two ids
		// differing only by case are two nodes. FString's own comparison would merge them.
		if ((*NodeObject)->TryGetStringField(TEXT("id"), Id) && Id.Equals(NodeId, ESearchCase::CaseSensitive))
		{
			return *NodeObject;
		}
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
