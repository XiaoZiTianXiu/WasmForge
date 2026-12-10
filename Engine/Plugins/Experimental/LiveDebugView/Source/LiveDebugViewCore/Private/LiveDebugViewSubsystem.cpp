// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewSubsystem.h"

#include "Algo/Count.h"
#include "Debug/DebugDrawService.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/Player.h"
#include "Engine/World.h"
#include "GameFramework/CheatManager.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "LiveDebugReflection.h"
#include "LiveDebugTracker.h"
#include "LiveDebugViewCheatExtension.h"
#include "LiveDebugViewDebugCamera.h"
#include "LiveDebugViewDrawing.h"
#include "LiveDebugViewEvaluator.h"
#include "LiveDebugViewJson.h"
#include "LiveDebugViewLog.h"
#include "LiveDebugViewReplicator.h"
#include "LiveDebugViewSendScheduler.h"
#include "Misc/App.h"
#include "Misc/Parse.h"
#include "Misc/StringOutputDevice.h"
#include "Serialization/MemoryWriter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveDebugViewSubsystem)

namespace UE::LiveDebugView::Private
{

constexpr int32 PreviewRowCount = 10;
constexpr double ReplicatorSyncSeconds = 1.0;
constexpr double TrackerSendSeconds = 0.1;

TAutoConsoleVariable<bool> CVarAllowClientRequests(
	TEXT("LiveDebugView.AllowClientRequests"),
	true,
	TEXT("Whether connected clients may forward Live Debug View requests to this server and get a replicator. Either way, only players with a cheat manager on the server, or whom the game mode allows cheats, can."));

TAutoConsoleVariable<bool> CVarAutoConnect(
	TEXT("LiveDebugView.AutoConnect"),
	false,
	TEXT("Clients ask the server for a replicator as soon as they have a player, so server views show without a request first. Always on while the MCP server is serving this process."));

constexpr double ConnectTimeoutSeconds = 3.0;
constexpr double FirstConnectRetrySeconds = 10.0;
constexpr double MaxConnectRetrySeconds = 60.0;
constexpr double CompletedResponseLifetimeSeconds = 60.0;
constexpr int32 MaxCompletedResponses = 64;

/** Most views and trackers one world keeps, whoever added them. */
constexpr int32 MaxViews = 64;
constexpr int32 MaxTrackers = 32;
/** Per remote player, so one player can't fill the world's slots. */
constexpr int32 MaxViewsPerPlayer = 16;
constexpr int32 MaxTrackersPerPlayer = 8;

/** How many of Items are private to Requester. */
template <typename ItemType>
int32 CountOwnedBy(const TArray<TSharedRef<ItemType>>& Items, const TMap<FString, TWeakObjectPtr<APlayerController>>& PrivateOwners, const APlayerController* Requester)
{
	return Algo::CountIf(Items, [&PrivateOwners, Requester](const TSharedRef<ItemType>& Item)
	{
		const TWeakObjectPtr<APlayerController>* Owner = PrivateOwners.Find(Item->Key);
		return Owner != nullptr && Owner->Get() == Requester;
	});
}

/** Samples (16 bytes each) all trackers and their per-viewer copies may keep together, about 256 MB. */
constexpr double MaxTotalTrackedSamples = 16000000.0;

/** Process-wide, so a call still polling after world travel can't collect a new world's request with the same id. */
int32 NextForwardedRequestId = 1;

TAutoConsoleVariable<bool> CVarEvaluateOnClient(
	TEXT("LiveDebugView.EvaluateOnClient"),
	false,
	TEXT("Clients evaluate requests against their own replicated world instead of forwarding them to the server."));

TAutoConsoleVariable<int32> CVarMaxReplicatedShapes(
	TEXT("LiveDebugView.MaxReplicatedShapes"),
	500,
	TEXT("Most shapes one view sends to a client. Larger views are cut off with an error asking for a tighter filter."));

FString PlayerName(const APlayerController* PlayerController)
{
	return PlayerController != nullptr ? PlayerController->GetName() : FString();
}

/** Serializes what a client draws, capped at LiveDebugView.MaxReplicatedShapes, without copying the result. */
FPayload SerializeForClient(const FViewResult& Result)
{
	const int32 MaxShapes = FMath::Max(1, CVarMaxReplicatedShapes.GetValueOnGameThread());
	const FString Note = FString::Printf(TEXT("Showing %d of %d shapes over the network (LiveDebugView.MaxReplicatedShapes); filter by distance, e.g. \"near\": {\"location\": \"$Viewer\", \"radius_m\": 50}"),
		MaxShapes, Result.Shapes.Num());

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	SaveDrawable(Writer, Result, MaxShapes, Note);
	return MakeSerializedPayload(MoveTemp(Bytes));
}

TArray<TSharedPtr<FJsonValue>> RowsToJson(const FViewResult& Result, int32 MaxRows)
{
	TArray<TSharedPtr<FJsonValue>> JsonRows;
	for (int32 RowIndex = 0; RowIndex < Result.Rows.Num() && RowIndex < MaxRows; ++RowIndex)
	{
		const FRow& Row = Result.Rows[RowIndex];
		TSharedRef<FJsonObject> JsonRow = MakeShared<FJsonObject>();
		JsonRow->SetStringField(TEXT("_object"), Row.Object.IsValid() ? Row.Object->GetName() : TEXT("(destroyed)"));
		for (int32 ColumnIndex = 0; ColumnIndex < Result.Columns.Num() && ColumnIndex < Row.Values.Num(); ++ColumnIndex)
		{
			JsonRow->SetField(Result.Columns[ColumnIndex], Row.Values[ColumnIndex].ToJson());
		}
		JsonRows.Add(MakeShared<FJsonValueObject>(JsonRow));
	}
	return JsonRows;
}

TArray<TSharedPtr<FJsonValue>> StringsToJson(const TArray<FString>& Strings)
{
	TArray<TSharedPtr<FJsonValue>> JsonStrings;
	for (const FString& String : Strings)
	{
		JsonStrings.Add(MakeShared<FJsonValueString>(String));
	}
	return JsonStrings;
}

TSharedRef<FJsonObject> MakeErrorsResponse(const TArray<FString>& Errors)
{
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), false);
	Response->SetArrayField(TEXT("errors"), StringsToJson(Errors));
	return Response;
}

FString StringParam(const FJsonObject& Params, const TCHAR* Name)
{
	FString Value;
	Params.TryGetStringField(Name, Value);
	return Value;
}

} // namespace UE::LiveDebugView::Private

// ---------------------------------------------------------------------------------------------------------------------
// Operations: one table drives dispatch, the console usage text and the help listing.

struct ULiveDebugViewSubsystem::FOperation
{
	FOperationInfo Info;
	/** Null for client-side operations, which Submit handles itself. */
	FOperationHandler Handler;
};

TConstArrayView<ULiveDebugViewSubsystem::FOperation> ULiveDebugViewSubsystem::GetOperationTable()
{
	static const FOperation Operations[] = {
		{ { TEXT("add_view"), TEXT("Spec"), false, TEXT("add_view(Spec): add or replace a view; Spec is the view spec JSON") }, &ThisClass::HandleAddView },
		{ { TEXT("add_tracker"), TEXT("Spec"), false, TEXT("add_tracker(Spec): add or replace a tracker; replacing resets its stats") }, &ThisClass::HandleAddTracker },
		{ { TEXT("query"), TEXT("Spec"), false, TEXT("query(Spec): evaluate a dataset once and return the rows") }, &ThisClass::HandleQuery },
		{ { TEXT("find_actors"), TEXT("Select"), false, TEXT("find_actors(Select): names, classes and distances for a select object") }, &ThisClass::HandleFindActors },
		{ { TEXT("describe_actor"), TEXT("Name"), false, TEXT("describe_actor(Name, Filter, Depth): valid expression paths on an actor (or $Viewer), with values") }, &ThisClass::HandleDescribeActor },
		{ { TEXT("remove_view"), TEXT("Id"), false, TEXT("remove_view(Id): remove a view or tracker") }, &ThisClass::HandleRemoveView },
		{ { TEXT("clear_views"), nullptr, false, TEXT("clear_views: remove shared views and trackers, or from a client the ones you added") }, &ThisClass::HandleClearViews },
		{ { TEXT("list_views"), nullptr, false, TEXT("list_views: views and trackers with rows, cost and errors") }, &ThisClass::HandleListViews },
		{ { TEXT("get_stats"), TEXT("Id"), false, TEXT("get_stats(Id): every stat for every row of a tracker, plus totals") }, &ThisClass::HandleGetStats },
		{ { TEXT("connect"), nullptr, true, TEXT("connect: client only, ask the server for a replicator now") }, nullptr },
		{ { TEXT("get_response"), TEXT("Id"), true, TEXT("get_response(Id): client only, collect the reply to a forwarded request") }, nullptr }
	};
	return Operations;
}

const ULiveDebugViewSubsystem::FOperation* ULiveDebugViewSubsystem::FindOperation(const FString& Name)
{
	return GetOperationTable().FindByPredicate([&Name](const FOperation& Operation) { return Name.Equals(Operation.Info.Name, ESearchCase::IgnoreCase); });
}

TConstArrayView<ULiveDebugViewSubsystem::FOperationInfo> ULiveDebugViewSubsystem::GetOperations()
{
	static const TArray<FOperationInfo> Infos = []
	{
		TArray<FOperationInfo> Result;
		for (const FOperation& Operation : GetOperationTable())
		{
			Result.Add(Operation.Info);
		}
		return Result;
	}();
	return Infos;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::MakeOperationParams(const FString& Operation, const FString& Argument)
{
	TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
	const FOperation* Found = FindOperation(Operation);
	if (Argument.IsEmpty() || Found == nullptr)
	{
		return Params;
	}

	// Specs and selects are JSON themselves, so they're passed as text; for other operations a JSON object is the parameters.
	const FString ArgumentParam = Found->Info.ArgumentParam != nullptr ? Found->Info.ArgumentParam : FString();
	const bool bJsonArgument = ArgumentParam == TEXT("Spec") || ArgumentParam == TEXT("Select");
	if (!bJsonArgument && Argument.StartsWith(TEXT("{")))
	{
		if (const TSharedPtr<FJsonObject> Object = UE::LiveDebugView::ParseJson(Argument))
		{
			return Object.ToSharedRef();
		}
	}
	if (!ArgumentParam.IsEmpty())
	{
		Params->SetStringField(ArgumentParam, Argument);
	}
	return Params;
}

ULiveDebugViewSubsystem::FSubmitResult ULiveDebugViewSubsystem::Submit(const FString& Operation, const FJsonObject& Params, bool bLogForwardedReply)
{
	using namespace UE::LiveDebugView;

	FSubmitResult Result;
	const FOperation* Found = FindOperation(Operation);
	if (Found == nullptr)
	{
		Result.Response = ExecuteRequest(Operation, Params, nullptr);
		return Result;
	}

	if (Found->Info.bClientSide)
	{
		if (Operation.Equals(TEXT("get_response"), ESearchCase::IgnoreCase))
		{
			return HandleGetResponse(Params, bLogForwardedReply);
		}
		Result.Response = HandleConnect();
		return Result;
	}

	switch (PrepareForwarding())
	{
	case EForwarding::Connecting:
		Result.Status = FSubmitResult::EStatus::Retry;
		Result.Response = MakeShared<FJsonObject>();
		Result.Response->SetBoolField(TEXT("ok"), true);
		Result.Response->SetBoolField(TEXT("retry"), true);
		Result.Response->SetStringField(TEXT("note"), TEXT("Connecting to the server's Live Debug View; send the same request again in half a second"));
		break;

	case EForwarding::Forward:
		// The server answers more than this with a busy error, and stops answering at all past twice it.
		if (PendingRequests.Num() >= FSendScheduler::MaxResponsesInFlight)
		{
			Result.Response = MakeErrorResponse(FString::Printf(TEXT("%d forwarded requests are still waiting for replies; collect them (get_response) first"), PendingRequests.Num()));
			Result.Response->SetBoolField(TEXT("busy"), true);
			break;
		}
		{
			// The server checks the length too, but a request too big for its reliable RPC never reaches it to be answered.
			const FString ParamsJson = JsonToString(Params);
			if (ParamsJson.Len() > GetMaxRequestLength(ParamsJson))
			{
				Result.Response = MakeErrorResponse(FString::Printf(TEXT("Request is %d characters; the limit is %d"), ParamsJson.Len(), GetMaxRequestLength(ParamsJson)));
				break;
			}
			Result.PendingId = ForwardRequest(Found->Info.Name, ParamsJson);
		}
		if (Result.PendingId == INDEX_NONE)
		{
			Result.Response = MakeErrorResponse(TEXT("Lost the server's Live Debug View replicator; send the request again"));
			break;
		}
		Result.Status = FSubmitResult::EStatus::Pending;
		if (bLogForwardedReply)
		{
			LoggedRequests.Add(Result.PendingId);
		}
		Result.Response = MakeShared<FJsonObject>();
		Result.Response->SetBoolField(TEXT("ok"), true);
		Result.Response->SetNumberField(TEXT("pending"), Result.PendingId);
		Result.Response->SetStringField(TEXT("note"), bLogForwardedReply
			? TEXT("Forwarded to the server; the reply is logged when it arrives")
			: TEXT("Forwarded to the server; call get_response with this id"));
		break;

	default:
		Result.Response = ExecuteRequest(Found->Info.Name, Params, nullptr);
		break;
	}
	return Result;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::ExecuteRequest(const FString& Operation, const FJsonObject& Params, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	if (Requester != nullptr)
	{
		UE_LOGF(LogLiveDebugView, Display, "%ls forwarded '%ls'", *Requester->GetName(), *Operation);
	}

	const FOperation* Found = FindOperation(Operation);
	TSharedRef<FJsonObject> Response = Found == nullptr
		? UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("Unknown operation '%s'"), *Operation))
		: Found->Handler == nullptr
		? UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("'%s' runs on the client that receives it and can't be forwarded"), *Operation))
		: (this->*Found->Handler)(Params, Requester);

	if (!Response->HasField(TEXT("mode")))
	{
		AddWorldInfo(*Response);
	}
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleAddView(const FJsonObject& Params, APlayerController* Requester)
{
	return AddView(UE::LiveDebugView::Private::StringParam(Params, TEXT("Spec")), Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleAddTracker(const FJsonObject& Params, APlayerController* Requester)
{
	return AddTracker(UE::LiveDebugView::Private::StringParam(Params, TEXT("Spec")), Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleQuery(const FJsonObject& Params, APlayerController* Requester)
{
	return Query(UE::LiveDebugView::Private::StringParam(Params, TEXT("Spec")), Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleFindActors(const FJsonObject& Params, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	// Built as JSON rather than by splicing text, so a malformed select is reported instead of producing odd JSON.
	TSharedPtr<FJsonObject> Select = MakeShared<FJsonObject>();
	const FString SelectJson = Private::StringParam(Params, TEXT("Select"));
	if (!SelectJson.IsEmpty())
	{
		Select = UE::LiveDebugView::ParseJson(SelectJson);
		if (!Select.IsValid())
		{
			return UE::LiveDebugView::MakeErrorResponse(TEXT("find_actors: Select must be a JSON object, e.g. {\"class\": \"Pawn\"}"));
		}
	}

	auto Column = [](const TCHAR* Name, const TCHAR* Expression, const TCHAR* Format = nullptr)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("name"), Name);
		Object->SetStringField(TEXT("expr"), Expression);
		if (Format != nullptr)
		{
			Object->SetStringField(TEXT("format"), Format);
		}
		return MakeShared<FJsonValueObject>(Object);
	};

	FJsonObject Dataset;
	Dataset.SetObjectField(TEXT("select"), Select);
	Dataset.SetNumberField(TEXT("limit"), 200);
	Dataset.SetArrayField(TEXT("columns"), {
		Column(TEXT("name"), TEXT("$Name")),
		Column(TEXT("class"), TEXT("$Class")),
		Column(TEXT("dist_m"), TEXT("$distance($Self, $Viewer)"), TEXT("%.1f")) });
	return Query(UE::LiveDebugView::JsonToString(Dataset), Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleDescribeActor(const FJsonObject& Params, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	const FString Name = Private::StringParam(Params, TEXT("Name"));
	UObject* Target = Name.Equals(TEXT("$Viewer"), ESearchCase::IgnoreCase)
		? (Requester != nullptr ? GetViewerFor(Requester) : GetViewer())
		: FindActorByName(GetWorld(), Name);
	if (Target == nullptr)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("No actor named '%s' in %s. Use find_actors to get names."), *Name, *GetWorld()->GetName()));
	}

	FDescribeOptions Options;
	Options.Filter = Private::StringParam(Params, TEXT("Filter"));
	int32 Depth = 1;
	Params.TryGetNumberField(TEXT("Depth"), Depth);
	Options.Depth = FMath::Max(1, Depth);
	return DescribeObject(Target, Options);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleRemoveView(const FJsonObject& Params, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	const FString Id = Private::StringParam(Params, TEXT("Id"));
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	if (Requester == nullptr)
	{
		Response->SetBoolField(TEXT("ok"), RemoveView(Id));
	}
	else
	{
		// Remote players may only remove what they added; shared views and other players' views are left alone.
		bool bRemoved = false;
		for (const FString& Key : { ViewKey(Id), TrackerKey(Id) })
		{
			if (PrivateOwners.FindRef(Key).Get() == Requester)
			{
				RemoveEntry(Key);
				bRemoved = true;
			}
		}
		Response->SetBoolField(TEXT("ok"), bRemoved);
		if (!bRemoved)
		{
			Response->SetArrayField(TEXT("errors"), Private::StringsToJson({ FString::Printf(TEXT("You have no view or tracker named '%s' (shared ones and other players' can't be removed from a client)"), *Id) }));
		}
	}
	Response->SetStringField(TEXT("id"), Id);
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleClearViews(const FJsonObject& Params, APlayerController* Requester)
{
	ClearViews(Requester);
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	Response->SetStringField(TEXT("cleared"), Requester != nullptr ? TEXT("views and trackers you added") : TEXT("shared views and trackers (players' private ones stay until they clear them or leave)"));
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleListViews(const FJsonObject& Params, APlayerController* Requester)
{
	return ListViews(Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleGetStats(const FJsonObject& Params, APlayerController* Requester)
{
	const FString Id = UE::LiveDebugView::Private::StringParam(Params, TEXT("Id"));
	if (Requester != nullptr && !IsVisibleTo(TrackerKey(Id), Requester))
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("Tracker '%s' belongs to another player"), *Id));
	}
	return GetStats(Id, Requester);
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::HandleConnect()
{
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	if (!IsClientLocal())
	{
		Response->SetBoolField(TEXT("ok"), false);
		Response->SetStringField(TEXT("note"), TEXT("This process has the authoritative world; there is no server to connect to"));
	}
	else
	{
		const bool bSent = SendConnectRequest();
		Response->SetBoolField(TEXT("ok"), bSent);
		Response->SetStringField(TEXT("note"), bSent ? TEXT("Asked the server for a replicator") : TEXT("No local player to connect with"));
	}
	AddWorldInfo(*Response);
	return Response;
}

ULiveDebugViewSubsystem::FSubmitResult ULiveDebugViewSubsystem::HandleGetResponse(const FJsonObject& Params, bool bLogForwardedReply)
{
	FSubmitResult Result;
	int32 RequestId = INDEX_NONE;
	if (!Params.TryGetNumberField(TEXT("Id"), RequestId))
	{
		LexFromString(RequestId, *UE::LiveDebugView::Private::StringParam(Params, TEXT("Id")));
	}

	bool bKnown = false;
	Result.Response = TakeForwardedResponse(RequestId, bKnown);
	if (Result.Response.IsValid())
	{
		return Result;
	}
	if (!bKnown)
	{
		Result.Response = UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("No forwarded request %d (already collected, or never sent from this client)"), RequestId));
		return Result;
	}

	if (bLogForwardedReply)
	{
		LoggedRequests.Add(RequestId);
	}
	Result.Status = FSubmitResult::EStatus::Pending;
	Result.PendingId = RequestId;
	Result.Response = MakeShared<FJsonObject>();
	Result.Response->SetBoolField(TEXT("ok"), true);
	Result.Response->SetBoolField(TEXT("pending"), true);
	return Result;
}

// ---------------------------------------------------------------------------------------------------------------------

ULiveDebugViewSubsystem* ULiveDebugViewSubsystem::FindAuthoritative(const UWorld* ContextWorld)
{
	if (ContextWorld != nullptr && ContextWorld->GetNetMode() != NM_Client)
	{
		return ContextWorld->GetSubsystem<ULiveDebugViewSubsystem>();
	}

	if (GEngine == nullptr)
	{
		return nullptr;
	}

	ULiveDebugViewSubsystem* ClientSubsystem = nullptr;
	for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
	{
		const UWorld* World = WorldContext.World();
		if (World == nullptr || (WorldContext.WorldType != EWorldType::PIE && WorldContext.WorldType != EWorldType::Game))
		{
			continue;
		}
		ULiveDebugViewSubsystem* Subsystem = World->GetSubsystem<ULiveDebugViewSubsystem>();
		if (Subsystem == nullptr)
		{
			continue;
		}
		if (World->GetNetMode() != NM_Client)
		{
			return Subsystem;
		}
		if (ClientSubsystem == nullptr && (ContextWorld == nullptr || World == ContextWorld))
		{
			ClientSubsystem = Subsystem;
		}
	}

	// A client connected to a separate server process has no authoritative world; evaluate its replicated copy instead.
	return ClientSubsystem;
}

bool ULiveDebugViewSubsystem::IsClientLocal() const
{
	return GetWorld()->GetNetMode() == NM_Client;
}

void ULiveDebugViewSubsystem::AddWorldInfo(FJsonObject& Response) const
{
	Response.SetStringField(TEXT("world"), GetWorld()->GetName());
	if (IsClientLocal())
	{
		Response.SetStringField(TEXT("mode"), TEXT("client-local: replicated data only (no AI controllers or other server-only state)"));
		if (!LocalFallbackReason.IsEmpty())
		{
			Response.SetStringField(TEXT("not_forwarded_because"), LocalFallbackReason);
		}
		return;
	}

	const ENetMode NetMode = GetWorld()->GetNetMode();
	Response.SetStringField(TEXT("mode"), NetMode == NM_DedicatedServer ? TEXT("authority (dedicated server)")
		: NetMode == NM_ListenServer ? TEXT("authority (listen server)")
		: TEXT("authority"));
	if (NetMode == NM_DedicatedServer || NetMode == NM_ListenServer)
	{
		int64 BytesSent = 0;
		int32 ViewerCount = 0;
		for (const ALiveDebugViewReplicator* Replicator : Replicators)
		{
			if (Replicator != nullptr)
			{
				BytesSent += Replicator->GetBytesSent();
				++ViewerCount;
			}
		}
		Response.SetNumberField(TEXT("replicated_viewers"), ViewerCount);
		Response.SetNumberField(TEXT("replicated_bytes"), static_cast<double>(BytesSent));
	}
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::AddView(const FString& SpecJson, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	TSharedRef<FActiveView> View = MakeShared<FActiveView>();
	TArray<FString> Errors;
	if (!ParseViewSpec(SpecJson, View->Spec, Errors))
	{
		return Private::MakeErrorsResponse(Errors);
	}

	View->Key = ViewKey(View->Spec.Id);
	const int32 ExistingIndex = Views.IndexOfByPredicate([&View](const TSharedRef<FActiveView>& Existing) { return Existing->Key == View->Key; });
	const bool bReplaced = ExistingIndex != INDEX_NONE;
	if (!CanRequesterClaim(View->Key, bReplaced, Requester))
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("View id '%s' is already used by a shared view or another player; pick a different id"), *View->Spec.Id));
	}
	if (!bReplaced && Views.Num() >= Private::MaxViews)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("This world already has %d views, the limit; remove some (remove_view, clear_views) first"), Views.Num()));
	}
	if (!bReplaced && Requester != nullptr && Private::CountOwnedBy(Views, PrivateOwners, Requester) >= Private::MaxViewsPerPlayer)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("You already have %d views, the per-player limit; remove some (remove_view, clear_views) first"), Private::MaxViewsPerPlayer));
	}

	if (Requester != nullptr)
	{
		PrivateOwners.Add(View->Key, Requester);
	}
	else
	{
		PrivateOwners.Remove(View->Key);
	}

	EvaluateView(*View);
	View->bNeedsSend = true;
	// A random first delay spreads views added together across frames instead of evaluating them all on the same ones.
	View->SecondsUntilEvaluation = FMath::FRandRange(0.0, 1.0 / View->Spec.Dataset.RateHz);
	SecondsUntilReplicatorSync = 0.0;

	if (bReplaced)
	{
		Views[ExistingIndex] = View;
	}
	else
	{
		Views.Add(View);
	}
	RefreshEntryKeys();

	UE_LOGF(LogLiveDebugView, Display, "%ls view '%ls': %d rows, %d shapes, %d errors",
		bReplaced ? TEXT("Replaced") : TEXT("Added"), *View->Spec.Id, View->Result.Rows.Num(), View->Result.Shapes.Num(), View->Result.Errors.Num());

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	Response->SetStringField(TEXT("id"), View->Spec.Id);
	Response->SetBoolField(TEXT("replaced"), bReplaced);
	AddWorldInfo(*Response);
	const UObject* Viewer = GetViewerForKey(View->Key);
	Response->SetStringField(TEXT("viewer"), Viewer != nullptr ? Viewer->GetName() : TEXT("(none)"));
	if (Requester != nullptr)
	{
		Response->SetStringField(TEXT("private_to"), Private::PlayerName(Requester));
	}
	Response->SetNumberField(TEXT("candidates"), View->Result.CandidateCount);
	Response->SetNumberField(TEXT("rows"), View->Result.Rows.Num());
	Response->SetNumberField(TEXT("shapes"), View->Result.Shapes.Num());
	Response->SetBoolField(TEXT("truncated"), View->Result.bTruncated);
	Response->SetArrayField(TEXT("errors"), Private::StringsToJson(View->Result.Errors));
	Response->SetArrayField(TEXT("preview"), Private::RowsToJson(View->Result, Private::PreviewRowCount));
	return Response;
}

ULiveDebugViewSubsystem::EForwarding ULiveDebugViewSubsystem::PrepareForwarding()
{
	using namespace UE::LiveDebugView;

	if (!IsClientLocal())
	{
		return EForwarding::Local;
	}
	if (Private::CVarEvaluateOnClient.GetValueOnGameThread())
	{
		LocalFallbackReason = TEXT("LiveDebugView.EvaluateOnClient is on");
		return EForwarding::Local;
	}
	if (LocalReplicator.IsValid())
	{
		LocalFallbackReason.Reset();
		return EForwarding::Forward;
	}

	const double Now = FPlatformTime::Seconds();
	if (ConnectRequestTime >= 0.0 && Now - ConnectRequestTime < Private::ConnectTimeoutSeconds)
	{
		return EForwarding::Connecting;
	}
	if (ConnectRequestTime < 0.0 || Now >= NextConnectRetryTime)
	{
		if (!SendConnectRequest())
		{
			LocalFallbackReason = TEXT("no local player to connect with");
			return EForwarding::Local;
		}
		return EForwarding::Connecting;
	}

	LocalFallbackReason = FString::Printf(TEXT("the server didn't start replicating to this player: it may not have Live Debug View, may not allow you cheats, or has LiveDebugView.AllowClientRequests off. Asking again in %.0f s"),
		NextConnectRetryTime - Now);
	return EForwarding::Local;
}

bool ULiveDebugViewSubsystem::SendConnectRequest()
{
	using namespace UE::LiveDebugView;

	APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	if (PlayerController == nullptr)
	{
		return false;
	}
	// ServerExec runs the command as this player on the server, where only cheat-enabled players have the extension that
	// handles it. It's sent on the controller itself, so it needs the player back while the debug camera has it.
	{
		const FScopedDebugCameraOwner RpcOwner(PlayerController);
		PlayerController->ServerExec(TEXT("LiveDebugViewConnect"));
	}
	ConnectRequestTime = FPlatformTime::Seconds();
	// If no replicator comes, the next attempt waits longer each time.
	NextConnectRetryTime = ConnectRequestTime + Private::ConnectTimeoutSeconds + ConnectRetryDelaySeconds;
	ConnectRetryDelaySeconds = FMath::Min(ConnectRetryDelaySeconds * 2.0, Private::MaxConnectRetrySeconds);
	UE_LOGF(LogLiveDebugView, Display, "Asked the server for a Live Debug View replicator");
	return true;
}

TDelegate<bool()>& ULiveDebugViewSubsystem::OnIsAgentTransportServing()
{
	static TDelegate<bool()> Delegate;
	return Delegate;
}

bool ULiveDebugViewSubsystem::WantsAutoConnect() const
{
	using namespace UE::LiveDebugView;

	if (!IsClientLocal() || LocalReplicator.IsValid() || Private::CVarEvaluateOnClient.GetValueOnGameThread())
	{
		return false;
	}
	// Never asked, or asked and the retry back-off has passed.
	if (ConnectRequestTime >= 0.0 && FPlatformTime::Seconds() < NextConnectRetryTime)
	{
		return false;
	}
	if (Private::CVarAutoConnect.GetValueOnGameThread())
	{
		return true;
	}
	const TDelegate<bool()>& IsAgentTransportServing = OnIsAgentTransportServing();
	return IsAgentTransportServing.IsBound() && IsAgentTransportServing.Execute();
}

void ULiveDebugViewSubsystem::RequestReplicator(APlayerController* PlayerController)
{
	if (PlayerController != nullptr && AreClientRequestsAllowed())
	{
		RequestedViewers.AddUnique(PlayerController);
		SecondsUntilReplicatorSync = 0.0;
	}
}

bool ULiveDebugViewSubsystem::AreClientRequestsAllowed()
{
	return UE::LiveDebugView::Private::CVarAllowClientRequests.GetValueOnGameThread();
}

int32 ULiveDebugViewSubsystem::ForwardRequest(const FString& Operation, const FString& ParamsJson)
{
	ALiveDebugViewReplicator* Replicator = LocalReplicator.Get();
	if (Replicator == nullptr)
	{
		return INDEX_NONE;
	}

	int32& NextRequestId = UE::LiveDebugView::Private::NextForwardedRequestId;
	const int32 RequestId = NextRequestId;
	NextRequestId = NextRequestId == MAX_int32 ? 1 : NextRequestId + 1;
	PendingRequests.Add(RequestId);
	Replicator->ServerRequest(RequestId, Operation, ParamsJson);
	return RequestId;
}

TSharedPtr<FJsonObject> ULiveDebugViewSubsystem::TakeForwardedResponse(int32 RequestId, bool& bOutKnown)
{
	PruneCompletedResponses();

	FCompletedResponse Completed;
	if (CompletedResponses.RemoveAndCopyValue(RequestId, Completed))
	{
		bOutKnown = true;
		TSharedPtr<FJsonObject> Response = UE::LiveDebugView::ParseJson(Completed.Json);
		if (!Response.IsValid())
		{
			Response = UE::LiveDebugView::MakeErrorResponse(TEXT("The server's response wasn't valid JSON"));
		}
		Response->SetBoolField(TEXT("forwarded"), true);
		return Response;
	}

	bOutKnown = PendingRequests.Contains(RequestId);
	return nullptr;
}

void ULiveDebugViewSubsystem::SetLocalReplicator(ALiveDebugViewReplicator* Replicator)
{
	using namespace UE::LiveDebugView;

	const bool bChanged = Replicator == nullptr || LocalReplicator.Get() != Replicator;
	LocalReplicator = Replicator;
	ConnectRequestTime = -1.0;
	ConnectRetryDelaySeconds = Private::FirstConnectRetrySeconds;

	// Results and replies belong to the replicator that carried them: a new one is sent every active result from scratch,
	// and replies to requests sent through the old one won't come.
	if (bChanged)
	{
		ReplicatedResults.Reset();
		const FString Lost = UE::LiveDebugView::JsonToString(*UE::LiveDebugView::MakeErrorResponse(TEXT("Lost the connection to the server before it replied")));
		// A copy: answering each one removes it from PendingRequests.
		const TSet<int32> Unanswered = PendingRequests;
		for (const int32 RequestId : Unanswered)
		{
			OnForwardedResponse(RequestId, Lost);
		}
		PruneCompletedResponses();
	}
}

bool ULiveDebugViewSubsystem::ClaimLocalReplicator(ALiveDebugViewReplicator& Replicator)
{
	// Its RPCs can arrive before its BeginPlay; with no current replicator it's the one the server is using.
	if (!LocalReplicator.IsValid())
	{
		SetLocalReplicator(&Replicator);
	}
	return LocalReplicator.Get() == &Replicator;
}

bool ULiveDebugViewSubsystem::IsAllowedLiveDebugView(APlayerController* PlayerController)
{
	if (PlayerController == nullptr)
	{
		return false;
	}
	// A cheat manager is the same test the connect cheat passes; AllowCheats alone is false for every player on a dedicated server.
	const UWorld* World = PlayerController->GetWorld();
	AGameModeBase* GameMode = World != nullptr ? World->GetAuthGameMode() : nullptr;
	return PlayerController->CheatManager != nullptr || (GameMode != nullptr && GameMode->AllowCheats(PlayerController));
}

void ULiveDebugViewSubsystem::ReleaseLocalReplicator(const ALiveDebugViewReplicator& Replicator)
{
	// A respawned replicator can begin play before the old one ends play; it's the current one by then.
	if (LocalReplicator.IsValid() && LocalReplicator.Get() != &Replicator)
	{
		return;
	}
	SetLocalReplicator(nullptr);
}

void ULiveDebugViewSubsystem::OnForwardedResponse(int32 RequestId, const FString& ResponseJson)
{
	if (!PendingRequests.Contains(RequestId))
	{
		return;
	}
	PendingRequests.Remove(RequestId);

	// Replies to logged requests go to the log instead of waiting to be collected.
	if (LoggedRequests.Remove(RequestId) > 0)
	{
		UE_LOGF(LogLiveDebugView, Display, "Reply to forwarded request %d: %ls", RequestId, *ResponseJson);
		return;
	}
	CompletedResponses.Add(RequestId, { ResponseJson, FPlatformTime::Seconds() });
	PruneCompletedResponses();
}

void ULiveDebugViewSubsystem::PruneCompletedResponses()
{
	using namespace UE::LiveDebugView;

	const double ExpiredBefore = FPlatformTime::Seconds() - Private::CompletedResponseLifetimeSeconds;
	for (auto It = CompletedResponses.CreateIterator(); It; ++It)
	{
		if (It->Value.ReceivedTime < ExpiredBefore)
		{
			It.RemoveCurrent();
		}
	}
	while (CompletedResponses.Num() > Private::MaxCompletedResponses)
	{
		int32 OldestId = INDEX_NONE;
		bool bFound = false;
		double OldestTime = TNumericLimits<double>::Max();
		for (const TPair<int32, FCompletedResponse>& Completed : CompletedResponses)
		{
			if (!bFound || Completed.Value.ReceivedTime < OldestTime)
			{
				OldestId = Completed.Key;
				OldestTime = Completed.Value.ReceivedTime;
				bFound = true;
			}
		}
		if (!bFound || CompletedResponses.Remove(OldestId) == 0)
		{
			break;
		}
	}
}

FString ULiveDebugViewSubsystem::ViewKey(const FString& Id)
{
	return TEXT("view:") + Id;
}

FString ULiveDebugViewSubsystem::TrackerKey(const FString& Id)
{
	return TEXT("tracker:") + Id;
}

UObject* ULiveDebugViewSubsystem::GetViewerForKey(const FString& Key) const
{
	if (const TWeakObjectPtr<APlayerController>* Owner = PrivateOwners.Find(Key))
	{
		return GetViewerFor(Owner->Get());
	}
	return GetViewer();
}

bool ULiveDebugViewSubsystem::IsVisibleTo(const FString& Key, const APlayerController* PlayerController) const
{
	const TWeakObjectPtr<APlayerController>* Owner = PrivateOwners.Find(Key);
	return Owner == nullptr || Owner->Get() == PlayerController;
}

bool ULiveDebugViewSubsystem::IsVisibleLocally(const FString& Key) const
{
	const TWeakObjectPtr<APlayerController>* Owner = PrivateOwners.Find(Key);
	return Owner == nullptr || (Owner->IsValid() && (*Owner)->IsLocalController());
}

bool ULiveDebugViewSubsystem::CanRequesterClaim(const FString& Key, bool bExists, const APlayerController* Requester) const
{
	if (Requester == nullptr || !bExists)
	{
		return true;
	}
	const TWeakObjectPtr<APlayerController>* Owner = PrivateOwners.Find(Key);
	return Owner != nullptr && Owner->Get() == Requester;
}

void ULiveDebugViewSubsystem::RefreshEntryKeys()
{
	EntryKeys.Reset();
	for (const TSharedRef<FActiveView>& View : Views)
	{
		EntryKeys.Add(View->Key);
	}
	for (const TSharedRef<FActiveTracker>& Tracker : Trackers)
	{
		EntryKeys.Add(Tracker->Key);
	}
}

void ULiveDebugViewSubsystem::RemoveEntry(const FString& Key)
{
	PrivateOwners.Remove(Key);
	Views.RemoveAll([&Key](const TSharedRef<FActiveView>& View) { return View->Key == Key; });
	Trackers.RemoveAll([&Key](const TSharedRef<FActiveTracker>& Tracker) { return Tracker->Key == Key; });
	RefreshEntryKeys();
}

void ULiveDebugViewSubsystem::RemoveOrphanedPrivateViews()
{
	TArray<FString> OrphanedKeys;
	for (const TPair<FString, TWeakObjectPtr<APlayerController>>& Owner : PrivateOwners)
	{
		if (!Owner.Value.IsValid())
		{
			OrphanedKeys.Add(Owner.Key);
		}
	}
	for (const FString& Key : OrphanedKeys)
	{
		UE_LOGF(LogLiveDebugView, Display, "Removing '%ls': the player who added it left", *Key);
		RemoveEntry(Key);
	}
}

bool ULiveDebugViewSubsystem::RemoveView(const FString& Id)
{
	const int32 CountBefore = Views.Num() + Trackers.Num();
	RemoveEntry(ViewKey(Id));
	RemoveEntry(TrackerKey(Id));
	return Views.Num() + Trackers.Num() < CountBefore;
}

void ULiveDebugViewSubsystem::ClearViews(APlayerController* Requester)
{
	if (Requester == nullptr)
	{
		Views.RemoveAll([this](const TSharedRef<FActiveView>& View) { return !PrivateOwners.Contains(View->Key); });
		Trackers.RemoveAll([this](const TSharedRef<FActiveTracker>& Tracker) { return !PrivateOwners.Contains(Tracker->Key); });
		RefreshEntryKeys();
		return;
	}

	TArray<FString> OwnedKeys;
	for (const TPair<FString, TWeakObjectPtr<APlayerController>>& Owner : PrivateOwners)
	{
		if (Owner.Value.Get() == Requester)
		{
			OwnedKeys.Add(Owner.Key);
		}
	}
	for (const FString& Key : OwnedKeys)
	{
		RemoveEntry(Key);
	}
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::ListViews(const APlayerController* Requester) const
{
	using namespace UE::LiveDebugView;

	TArray<TSharedPtr<FJsonValue>> JsonViews;
	for (const TSharedRef<FActiveView>& View : Views)
	{
		if (Requester != nullptr && !IsVisibleTo(View->Key, Requester))
		{
			continue;
		}

		TArray<FString> ViewTypes;
		for (const FViewSpec& ViewSpec : View->Spec.Views)
		{
			ViewTypes.Add(GetViewTypeName(ViewSpec.Type));
		}

		// A shared view that uses $Viewer is evaluated again for each remote viewer; report what this requester sees.
		const FViewResult* Result = &View->Result;
		FViewResult RequesterResult;
		if (Requester != nullptr && View->Spec.bUsesViewer && !PrivateOwners.Contains(View->Key))
		{
			UObject* RequesterViewer = GetViewerFor(const_cast<APlayerController*>(Requester));
			if (View->EvaluatedViewer.Get() != RequesterViewer)
			{
				UE::LiveDebugView::EvaluateView(View->Spec, *GetWorld(), RequesterViewer, RequesterResult);
				Result = &RequesterResult;
			}
		}

		TSharedRef<FJsonObject> JsonView = MakeShared<FJsonObject>();
		JsonView->SetStringField(TEXT("id"), View->Spec.Id);
		JsonView->SetStringField(TEXT("private_to"), Private::PlayerName(PrivateOwners.FindRef(View->Key).Get()));
		JsonView->SetArrayField(TEXT("views"), Private::StringsToJson(ViewTypes));
		JsonView->SetNumberField(TEXT("rate_hz"), View->Spec.Dataset.RateHz);
		JsonView->SetNumberField(TEXT("candidates"), Result->CandidateCount);
		JsonView->SetNumberField(TEXT("rows"), Result->Rows.Num());
		JsonView->SetNumberField(TEXT("shapes"), Result->Shapes.Num());
		JsonView->SetNumberField(TEXT("eval_ms"), Result->EvaluationMs);
		JsonView->SetBoolField(TEXT("truncated"), Result->bTruncated);
		JsonView->SetArrayField(TEXT("errors"), Private::StringsToJson(Result->Errors));
		JsonViews.Add(MakeShared<FJsonValueObject>(JsonView));
	}

	TArray<TSharedPtr<FJsonValue>> JsonTrackers;
	for (const TSharedRef<FActiveTracker>& Entry : Trackers)
	{
		if (Requester != nullptr && !IsVisibleTo(Entry->Key, Requester))
		{
			continue;
		}

		// A remote requester's own copy of a shared tracker that uses $Viewer, as get_stats and replication read; replication
		// creates it once they're connected.
		const FTracker* Tracker = &Entry->Tracker;
		if (Requester != nullptr && UsesViewerTrackers(*Entry))
		{
			for (const TPair<TWeakObjectPtr<APlayerController>, TUniquePtr<FTracker>>& ViewerTracker : Entry->ViewerTrackers)
			{
				if (ViewerTracker.Key.Get() == Requester && ViewerTracker.Value.IsValid())
				{
					Tracker = ViewerTracker.Value.Get();
				}
			}
		}
		TSharedRef<FJsonObject> JsonTracker = MakeShared<FJsonObject>();
		JsonTracker->SetStringField(TEXT("id"), Tracker->GetSpec().Id);
		JsonTracker->SetStringField(TEXT("private_to"), Private::PlayerName(PrivateOwners.FindRef(Entry->Key).Get()));
		JsonTracker->SetNumberField(TEXT("rows"), Tracker->GetRowCount());
		JsonTracker->SetNumberField(TEXT("max_rows"), Tracker->GetSpec().MaxRows);
		JsonTracker->SetNumberField(TEXT("metrics"), Tracker->GetSpec().Metrics.Num());
		JsonTracker->SetNumberField(TEXT("window_s"), Tracker->GetSpec().WindowSeconds);
		JsonTracker->SetNumberField(TEXT("rate_hz"), Tracker->GetSpec().RateHz);
		JsonTracker->SetArrayField(TEXT("errors"), Private::StringsToJson(Tracker->GetResult().Errors));
		JsonTrackers.Add(MakeShared<FJsonValueObject>(JsonTracker));
	}

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	AddWorldInfo(*Response);
	Response->SetArrayField(TEXT("views"), JsonViews);
	Response->SetArrayField(TEXT("trackers"), JsonTrackers);
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::AddTracker(const FString& SpecJson, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	FTrackerSpec Spec;
	TArray<FString> Errors;
	if (!ParseTrackerSpec(SpecJson, Spec, Errors))
	{
		return Private::MakeErrorsResponse(Errors);
	}

	const FString Id = Spec.Id;
	const FString Key = TrackerKey(Id);
	const int32 ExistingIndex = Trackers.IndexOfByPredicate([&Key](const TSharedRef<FActiveTracker>& Existing) { return Existing->Key == Key; });
	const bool bReplaced = ExistingIndex != INDEX_NONE;
	if (!CanRequesterClaim(Key, bReplaced, Requester))
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("Tracker id '%s' is already used by a shared tracker or another player; pick a different id"), *Id));
	}
	if (!bReplaced && Trackers.Num() >= Private::MaxTrackers)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("This world already has %d trackers, the limit; remove some (remove_view, clear_views) first"), Trackers.Num()));
	}
	if (!bReplaced && Requester != nullptr && Private::CountOwnedBy(Trackers, PrivateOwners, Requester) >= Private::MaxTrackersPerPlayer)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("You already have %d trackers, the per-player limit; remove some (remove_view, clear_views) first"), Private::MaxTrackersPerPlayer));
	}
	const double TrackedSamples = GetTotalTrackedSamples(bReplaced ? &Trackers[ExistingIndex].Get() : nullptr) + GetTrackerSampleCost(Spec);
	if (TrackedSamples > Private::MaxTotalTrackedSamples)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("Trackers in this world would keep %.0f samples; the limit is %.0f. Lower max_rows, rate_hz, window_s or history keep, or remove other trackers."),
			TrackedSamples, Private::MaxTotalTrackedSamples));
	}

	TSharedRef<FActiveTracker> Entry = MakeShared<FActiveTracker>(Key, MoveTemp(Spec), GetWorld()->GetTimeSeconds());
	if (Requester != nullptr)
	{
		PrivateOwners.Add(Key, Requester);
	}
	else
	{
		PrivateOwners.Remove(Key);
	}
	Entry->Tracker.Tick(*GetWorld(), GetViewerForKey(Key), 0.0f);
	SecondsUntilReplicatorSync = 0.0;

	if (bReplaced)
	{
		Trackers[ExistingIndex] = Entry;
	}
	else
	{
		Trackers.Add(Entry);
	}
	RefreshEntryKeys();

	UE_LOGF(LogLiveDebugView, Display, "%ls tracker '%ls': %d rows", bReplaced ? TEXT("Replaced") : TEXT("Added"), *Id, Entry->Tracker.GetRowCount());

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	Response->SetStringField(TEXT("id"), Id);
	Response->SetBoolField(TEXT("replaced"), bReplaced);
	AddWorldInfo(*Response);
	Response->SetNumberField(TEXT("rows"), Entry->Tracker.GetRowCount());
	Response->SetArrayField(TEXT("errors"), Private::StringsToJson(Entry->Tracker.GetResult().Errors));
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::GetStats(const FString& Id, APlayerController* Requester)
{
	using namespace UE::LiveDebugView;

	const FString Key = TrackerKey(Id);
	const TSharedRef<FActiveTracker>* Entry = Trackers.FindByPredicate([&Key](const TSharedRef<FActiveTracker>& Candidate) { return Candidate->Key == Key; });
	if (Entry == nullptr)
	{
		return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("No tracker named '%s'"), *Id));
	}

	// A shared tracker that uses $Viewer keeps one tracker per remote viewer; the requester reads their own, created now if
	// it doesn't exist yet, never the base tracker that follows another viewer.
	if (Requester != nullptr && UsesViewerTrackers(**Entry))
	{
		const FTracker* ViewerTracker = FindOrAddViewerTracker(**Entry, *Requester);
		if (ViewerTracker == nullptr)
		{
			return UE::LiveDebugView::MakeErrorResponse(FString::Printf(TEXT("Tracker '%s' can't keep another copy for you: the server's trackers are at their sample budget"), *Id));
		}
		TSharedRef<FJsonObject> Response = ViewerTracker->GetStatsJson(*GetWorld(), GetViewerFor(Requester));
		AddWorldInfo(*Response);
		return Response;
	}
	TSharedRef<FJsonObject> Response = (*Entry)->Tracker.GetStatsJson(*GetWorld(), GetViewerForKey(Key));
	AddWorldInfo(*Response);
	return Response;
}

TSharedRef<FJsonObject> ULiveDebugViewSubsystem::Query(const FString& DatasetJson, APlayerController* Requester) const
{
	using namespace UE::LiveDebugView;

	FDatasetSpec Dataset;
	TArray<FString> Errors;
	if (!ParseDatasetSpec(DatasetJson, Dataset, Errors))
	{
		return Private::MakeErrorsResponse(Errors);
	}

	FViewResult Result;
	UE::LiveDebugView::EvaluateDataset(Dataset, *GetWorld(), Requester != nullptr ? GetViewerFor(Requester) : GetViewer(), Result);

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	AddWorldInfo(*Response);
	Response->SetNumberField(TEXT("candidates"), Result.CandidateCount);
	Response->SetBoolField(TEXT("truncated"), Result.bTruncated);
	Response->SetArrayField(TEXT("columns"), Private::StringsToJson(Result.Columns));
	Response->SetArrayField(TEXT("rows"), Private::RowsToJson(Result, Result.Rows.Num()));
	Response->SetArrayField(TEXT("errors"), Private::StringsToJson(Result.Errors));
	return Response;
}

UObject* ULiveDebugViewSubsystem::GetViewer() const
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (UObject* Viewer = GetViewerFor(It->Get()))
		{
			return Viewer;
		}
	}
	return nullptr;
}

UObject* ULiveDebugViewSubsystem::GetViewerFor(APlayerController* PlayerController)
{
	if (PlayerController == nullptr)
	{
		return nullptr;
	}
	if (APawn* Pawn = PlayerController->GetPawn())
	{
		return Pawn;
	}
	if (AActor* ViewTarget = PlayerController->GetViewTarget())
	{
		return ViewTarget;
	}
	return PlayerController;
}

void ULiveDebugViewSubsystem::SetReplicatedResult(const FString& Id, UE::LiveDebugView::FViewResult&& Result)
{
	ReplicatedResults.Add(Id, MoveTemp(Result));
}

void ULiveDebugViewSubsystem::RemoveReplicatedResult(const FString& Id)
{
	ReplicatedResults.Remove(Id);
}

void ULiveDebugViewSubsystem::RemoveStaleViewerTrackers(FActiveTracker& Entry)
{
	if (!UsesViewerTrackers(Entry) || Replicators.IsEmpty())
	{
		Entry.ViewerTrackers.Reset();
		return;
	}

	for (auto It = Entry.ViewerTrackers.CreateIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Key.Get();
		const bool bHasReplicator = PlayerController != nullptr && Replicators.ContainsByPredicate([PlayerController](const ALiveDebugViewReplicator* Replicator)
		{
			return Replicator->GetOwningPlayerController() == PlayerController;
		});
		if (!bHasReplicator)
		{
			It.RemoveCurrent();
		}
	}
}

void ULiveDebugViewSubsystem::TickViewerTrackers(FActiveTracker& Entry, float DeltaTime)
{
	using namespace UE::LiveDebugView;

	RemoveStaleViewerTrackers(Entry);
	if (!UsesViewerTrackers(Entry))
	{
		return;
	}

	for (const ALiveDebugViewReplicator* Replicator : Replicators)
	{
		APlayerController* PlayerController = Replicator->GetOwningPlayerController();
		if (PlayerController == nullptr)
		{
			continue;
		}
		const bool bExisted = Entry.ViewerTrackers.Contains(PlayerController);
		FTracker* ViewerTracker = FindOrAddViewerTracker(Entry, *PlayerController);
		if (bExisted && ViewerTracker != nullptr)
		{
			ViewerTracker->Tick(*GetWorld(), GetViewerFor(PlayerController), DeltaTime);
		}
	}
}

bool ULiveDebugViewSubsystem::UsesViewerTrackers(const FActiveTracker& Entry) const
{
	// Stats build up over time, so unlike a view a tracker can't just be evaluated again for another viewer: a shared
	// tracker that uses $Viewer keeps a tracker of its own for each remote viewer. Private ones already use their owner.
	return Entry.Tracker.GetSpec().bUsesViewer && !PrivateOwners.Contains(Entry.Key);
}

UE::LiveDebugView::FTracker* ULiveDebugViewSubsystem::FindOrAddViewerTracker(FActiveTracker& Entry, APlayerController& PlayerController)
{
	using namespace UE::LiveDebugView;

	if (const TUniquePtr<FTracker>* Existing = Entry.ViewerTrackers.Find(&PlayerController); Existing != nullptr && Existing->IsValid())
	{
		return Existing->Get();
	}
	if (GetTotalTrackedSamples() + UE::LiveDebugView::GetTrackerSampleCost(Entry.Tracker.GetSpec()) > Private::MaxTotalTrackedSamples)
	{
		return nullptr;
	}
	TUniquePtr<FTracker>& ViewerTracker = Entry.ViewerTrackers.Add(&PlayerController, MakeUnique<FTracker>(Entry.Tracker.GetSpec(), GetWorld()->GetTimeSeconds()));
	ViewerTracker->Tick(*GetWorld(), GetViewerFor(&PlayerController), 0.0f);
	return ViewerTracker.Get();
}

double ULiveDebugViewSubsystem::GetTotalTrackedSamples(const FActiveTracker* Excluded) const
{
	double Total = 0.0;
	for (const TSharedRef<FActiveTracker>& Entry : Trackers)
	{
		if (&Entry.Get() != Excluded)
		{
			Total += (1 + Entry->ViewerTrackers.Num()) * UE::LiveDebugView::GetTrackerSampleCost(Entry->Tracker.GetSpec());
		}
	}
	return Total;
}

bool ULiveDebugViewSubsystem::HasRemoteViewers() const
{
	const ENetMode NetMode = GetWorld()->GetNetMode();
	return NetMode == NM_DedicatedServer || NetMode == NM_ListenServer;
}

void ULiveDebugViewSubsystem::SyncReplicators()
{
	// Destroying a controller doesn't destroy the actors it owns, so a departed player's replicator is destroyed here.
	Replicators.RemoveAll([](ALiveDebugViewReplicator* Replicator)
	{
		if (!IsValid(Replicator))
		{
			return true;
		}
		if (!IsValid(Replicator->GetOwningPlayerController()))
		{
			Replicator->Destroy();
			return true;
		}
		return false;
	});

	RemoveOrphanedPrivateViews();
	RequestedViewers.RemoveAll([](const TWeakObjectPtr<APlayerController>& Viewer) { return !Viewer.IsValid(); });

	// Only players whose clients connected get a replicator, and with it the shared views. Private views can only come
	// from a connected player, so they're covered too.
	auto WantsReplicator = [this](APlayerController* PlayerController)
	{
		return AreClientRequestsAllowed() && RequestedViewers.Contains(PlayerController) && IsAllowedLiveDebugView(PlayerController);
	};

	for (int32 Index = Replicators.Num() - 1; Index >= 0; --Index)
	{
		if (!WantsReplicator(Replicators[Index]->GetOwningPlayerController()))
		{
			Replicators[Index]->Destroy();
			Replicators.RemoveAt(Index);
		}
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PlayerController = It->Get();
		// Local controllers (listen server hosts) draw this world's views directly.
		if (PlayerController == nullptr || PlayerController->IsLocalController() || !WantsReplicator(PlayerController))
		{
			continue;
		}
		const bool bHasReplicator = Replicators.ContainsByPredicate([PlayerController](const ALiveDebugViewReplicator* Replicator)
		{
			return Replicator->GetOwningPlayerController() == PlayerController;
		});
		if (bHasReplicator)
		{
			continue;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Owner = PlayerController;
		SpawnParameters.ObjectFlags |= RF_Transient;
		if (ALiveDebugViewReplicator* Replicator = GetWorld()->SpawnActor<ALiveDebugViewReplicator>(SpawnParameters))
		{
			Replicators.Add(Replicator);
			UE_LOGF(LogLiveDebugView, Display, "Replicating debug views to %ls", *PlayerController->GetName());
		}
	}
}

void ULiveDebugViewSubsystem::UpdateReplication(float DeltaTime)
{
	using namespace UE::LiveDebugView;

	SecondsUntilReplicatorSync -= DeltaTime;
	if (SecondsUntilReplicatorSync <= 0.0)
	{
		SyncReplicators();
		SecondsUntilReplicatorSync = Private::ReplicatorSyncSeconds;
	}
	if (Replicators.IsEmpty())
	{
		return;
	}

	SecondsUntilTrackerSend -= DeltaTime;
	const bool bSendTrackers = SecondsUntilTrackerSend <= 0.0;
	if (bSendTrackers)
	{
		SecondsUntilTrackerSend = Private::TrackerSendSeconds;
	}

	// Each result is serialized at most once per tick and the same payload goes to every replicator that gets it; only
	// views that depend on the viewer are evaluated again for viewers other than the one their result is for.
	TMap<const FActiveView*, FPayload> ViewPayloads;
	TMap<const FActiveTracker*, FPayload> TrackerPayloads;
	auto SharedPayload = [](auto& Cache, const auto* Key, const FViewResult& Result)
	{
		if (const FPayload* Existing = Cache.Find(Key))
		{
			return *Existing;
		}
		return Cache.Add(Key, Private::SerializeForClient(Result));
	};

	for (ALiveDebugViewReplicator* Replicator : Replicators)
	{
		APlayerController* PlayerController = Replicator->GetOwningPlayerController();
		UObject* Viewer = GetViewerFor(PlayerController);

		for (const TSharedRef<FActiveView>& View : Views)
		{
			if (!IsVisibleTo(View->Key, PlayerController))
			{
				continue;
			}
			// Unevaluated views (paused, or between evaluations) still go to a replicator that doesn't have them yet.
			if (!View->bEvaluatedThisTick && !View->bNeedsSend && Replicator->HasResult(View->Key))
			{
				continue;
			}
			if (View->Spec.bUsesViewer && View->EvaluatedViewer.Get() != Viewer)
			{
				FViewResult ViewerResult;
				UE::LiveDebugView::EvaluateView(View->Spec, *GetWorld(), Viewer, ViewerResult);
				Replicator->QueueResult(View->Key, Private::SerializeForClient(ViewerResult));
			}
			else
			{
				Replicator->QueueResult(View->Key, SharedPayload(ViewPayloads, &View.Get(), View->Result));
			}
		}
		if (bSendTrackers)
		{
			for (const TSharedRef<FActiveTracker>& Tracker : Trackers)
			{
				if (!IsVisibleTo(Tracker->Key, PlayerController))
				{
					continue;
				}
				// Created here as well as in Tick, so a viewer that just connected (or connected while paused) never gets
				// another player's stats.
				if (PlayerController != nullptr && UsesViewerTrackers(*Tracker))
				{
					// Over the sample budget this viewer gets an error rather than stats evaluated for someone else, or a
					// replaced tracker's old result.
					if (const FTracker* ViewerTracker = FindOrAddViewerTracker(*Tracker, *PlayerController))
					{
						Replicator->QueueResult(Tracker->Key, Private::SerializeForClient(ViewerTracker->GetResult()));
					}
					else
					{
						FViewResult OverBudget;
						OverBudget.AddUniqueError(Tracker->Tracker.GetSpec().Id, TEXT("no copy of this tracker for you: the server's trackers are at their sample budget"));
						Replicator->QueueResult(Tracker->Key, Private::SerializeForClient(OverBudget));
					}
				}
				else
				{
					Replicator->QueueResult(Tracker->Key, SharedPayload(TrackerPayloads, &Tracker.Get(), Tracker->Tracker.GetResult()));
				}
			}
		}
		Replicator->Flush(DeltaTime, [this, PlayerController](const FString& Key)
		{
			return EntryKeys.Contains(Key) && IsVisibleTo(Key, PlayerController);
		});
	}

	for (const TSharedRef<FActiveView>& View : Views)
	{
		View->bNeedsSend = false;
	}
}

void ULiveDebugViewSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Also registered here: cooked builds whose plugin manifest omits Live Debug View never start the module.
	ULiveDebugViewCheatExtension::Register();

	if (!IsRunningDedicatedServer())
	{
		DebugDrawHandle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateUObject(this, &ThisClass::DrawCanvas));
	}
}

void ULiveDebugViewSubsystem::Deinitialize()
{
	if (DebugDrawHandle.IsValid())
	{
		UDebugDrawService::Unregister(DebugDrawHandle);
		DebugDrawHandle.Reset();
	}
	Views.Reset();
	Trackers.Reset();
	EntryKeys.Reset();
	ReplicatedResults.Reset();
	Replicators.Reset();

	Super::Deinitialize();
}

void ULiveDebugViewSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (WantsAutoConnect())
	{
		SendConnectRequest();
	}
	if (!CompletedResponses.IsEmpty())
	{
		PruneCompletedResponses();
	}

	// Destroyed outside SyncReplicators (level teardown, say), GC nulls the entry.
	Replicators.RemoveAll([](const ALiveDebugViewReplicator* Replicator) { return !IsValid(Replicator); });

	// While paused nothing changes, so views and trackers hold their last results; drawing and replication carry on.
	if (!GetWorld()->IsPaused())
	{
		// Views refresh per real second so they stay live under slomo; trackers keep game time so their rates match gameplay.
		const double RealDeltaTime = FApp::GetDeltaTime();
		for (const TSharedRef<FActiveView>& View : Views)
		{
			View->SecondsUntilEvaluation -= RealDeltaTime;
			View->bEvaluatedThisTick = View->SecondsUntilEvaluation <= 0.0;
			if (View->bEvaluatedThisTick)
			{
				EvaluateView(*View);
				// Keeps the overshoot so the average rate is the one asked for, but a hitch doesn't cause a burst.
				View->SecondsUntilEvaluation = FMath::Max(View->SecondsUntilEvaluation + 1.0 / View->Spec.Dataset.RateHz, 0.0);
			}
		}

		for (const TSharedRef<FActiveTracker>& Tracker : Trackers)
		{
			Tracker->Tracker.Tick(*GetWorld(), GetViewerForKey(Tracker->Key), DeltaTime);
			TickViewerTrackers(*Tracker, DeltaTime);
		}
	}
	else
	{
		for (const TSharedRef<FActiveView>& View : Views)
		{
			View->bEvaluatedThisTick = false;
		}
		// Copies for viewers that left still count against the sample budget.
		for (const TSharedRef<FActiveTracker>& Tracker : Trackers)
		{
			RemoveStaleViewerTrackers(*Tracker);
		}
	}

	if (HasRemoteViewers())
	{
		// Bandwidth is per real second and the ack timeout runs on real time, so slomo and pause mustn't scale them.
		UpdateReplication(static_cast<float>(FApp::GetDeltaTime()));
	}

	// Each world draws its own views plus whatever its server replicated to it. In single-process PIE that means the
	// client worlds draw through replication, the same path a separate server uses.
	if (HasLocalPlayer())
	{
		for (const TSharedRef<FActiveView>& View : Views)
		{
			if (IsVisibleLocally(View->Key))
			{
				UE::LiveDebugView::DrawShapes(*GetWorld(), View->Result);
			}
		}
		for (const TPair<FString, UE::LiveDebugView::FViewResult>& Replicated : ReplicatedResults)
		{
			UE::LiveDebugView::DrawShapes(*GetWorld(), Replicated.Value);
		}
	}
}

bool ULiveDebugViewSubsystem::IsTickable() const
{
	return !Views.IsEmpty() || !Trackers.IsEmpty() || !Replicators.IsEmpty() || !RequestedViewers.IsEmpty() || !ReplicatedResults.IsEmpty()
		|| !CompletedResponses.IsEmpty() || WantsAutoConnect();
}

bool ULiveDebugViewSubsystem::IsTickableWhenPaused() const
{
	return true;
}

TStatId ULiveDebugViewSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(ULiveDebugViewSubsystem, STATGROUP_Tickables);
}

bool ULiveDebugViewSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void ULiveDebugViewSubsystem::EvaluateView(FActiveView& View) const
{
	UObject* Viewer = GetViewerForKey(View.Key);
	View.Result = UE::LiveDebugView::FViewResult();
	UE::LiveDebugView::EvaluateView(View.Spec, *GetWorld(), Viewer, View.Result);
	View.EvaluatedViewer = Viewer;
}

void ULiveDebugViewSubsystem::DrawCanvas(UCanvas* Canvas, APlayerController* PlayerController)
{
	using namespace UE::LiveDebugView;

	if (Canvas == nullptr || PlayerController == nullptr || PlayerController->GetWorld() != GetWorld())
	{
		return;
	}

	TArray<const FViewResult*> Results;
	for (const TSharedRef<FActiveView>& View : Views)
	{
		if (IsVisibleLocally(View->Key))
		{
			Results.Add(&View->Result);
		}
	}
	for (const TSharedRef<FActiveTracker>& Tracker : Trackers)
	{
		if (IsVisibleLocally(Tracker->Key))
		{
			Results.Add(&Tracker->Tracker.GetResult());
		}
	}
	for (const TPair<FString, FViewResult>& Replicated : ReplicatedResults)
	{
		Results.Add(&Replicated.Value);
	}
	DrawResultsOnCanvas(*Canvas, Results);
}

bool ULiveDebugViewSubsystem::HasLocalPlayer() const
{
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() != NM_DedicatedServer && GEngine != nullptr && GEngine->GetFirstLocalPlayerController(World) != nullptr;
}
