// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewMcpTools.h"

#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformTime.h"
#include "IModelContextProtocolTool.h"
#include "LiveDebugExpression.h"
#include "LiveDebugViewJson.h"
#include "LiveDebugViewSubsystem.h"
#include "Misc/SlowTask.h"
#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolToolResults.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::LiveDebugView::Mcp::Private
{

/** How long a tool waits for a forwarded request's reply before handing back its pending id for debugview_get_response. */
constexpr double ForwardedReplyWaitSeconds = 15.0;
constexpr float PollIntervalSeconds = 0.05f;

const TCHAR* const ToolPrefix = TEXT("debugview_");
const TCHAR* const NoWorldMessage = TEXT("No game world in this process yet. Start PIE, a standalone game, or connect the client to a server.");
const TCHAR* const WorldGoneMessage = TEXT("The game world this call was sent to has ended (PIE stopped or the map changed); call the tool again.");

enum class EParamType : uint8
{
	String,
	Integer,
	/** A JSON object (JSON text is accepted too), handed to the operation as text. */
	JsonObject
};

struct FParam
{
	const TCHAR* Name;
	EParamType Type;
	bool bRequired;
	const TCHAR* Description;
};

struct FToolDefinition
{
	const TCHAR* Operation;
	const TCHAR* Description;
	bool bReadOnly;
	TArray<FParam> Params;
};

const TArray<FToolDefinition>& GetToolDefinitions()
{
	static const TArray<FToolDefinition> Definitions = {
		{ TEXT("add_view"), TEXT("Add or replace a live debug view (world shapes, labels, on-screen table) from a spec. Returns errors with JSON paths, or a preview of the first evaluation."), false, {
			{ TEXT("Spec"), EParamType::JsonObject, true, TEXT("View spec: {\"id\", \"select\", \"let\", \"columns\", \"sort\", \"limit\", \"rate_hz\", \"views\": [...]}. Call debugview_help for the language reference.") } } },
		{ TEXT("remove_view"), TEXT("Remove a live debug view or tracker by id."), false, {
			{ TEXT("Id"), EParamType::String, true, TEXT("The view's or tracker's id.") } } },
		{ TEXT("clear_views"), TEXT("Remove shared live debug views and trackers (or, from a connected client, only your own)."), false, {} },
		{ TEXT("list_views"), TEXT("List live debug views and trackers with row counts, evaluation cost and their latest errors."), true, {} },
		{ TEXT("query"), TEXT("Evaluate a dataset once and return its rows without drawing anything."), true, {
			{ TEXT("Spec"), EParamType::JsonObject, true, TEXT("Dataset: {\"select\", \"let\", \"columns\", \"sort\", \"descending\", \"limit\"}.") } } },
		{ TEXT("find_actors"), TEXT("Find actors from a selector; returns names, classes and distance from the viewer, usable with debugview_describe_actor."), true, {
			{ TEXT("Select"), EParamType::JsonObject, true, TEXT("Selector, e.g. {\"class\": \"Pawn\", \"near\": {\"location\": \"$Viewer\", \"radius_m\": 100}}.") } } },
		{ TEXT("describe_actor"), TEXT("List the expression paths valid on an actor with their types and current values: properties, callable functions and components."), true, {
			{ TEXT("Name"), EParamType::String, true, TEXT("Actor object name from debugview_find_actors, or \"$Viewer\" for the local player's pawn.") },
			{ TEXT("Filter"), EParamType::String, false, TEXT("Case-insensitive substring to match against paths.") },
			{ TEXT("Depth"), EParamType::Integer, false, TEXT("1 (default) for the actor's own members; 2-4 also expand components, referenced objects and structs.") } } },
		{ TEXT("add_tracker"), TEXT("Add or replace (and reset) a tracker that counts events and samples values per row over a rolling window, drawn as a live table."), false, {
			{ TEXT("Spec"), EParamType::JsonObject, true, TEXT("Tracker spec: {\"id\", \"select\", \"let\", \"window_s\", \"rate_hz\", \"metrics\": [...], \"computed\": [...], \"table\": {...}}.") } } },
		{ TEXT("get_stats"), TEXT("Get every stat for every row of a tracker, plus totals."), true, {
			{ TEXT("Id"), EParamType::String, true, TEXT("The tracker's id.") } } },
		{ TEXT("get_response"), TEXT("Collect the reply to a request this client forwarded to its server, when a tool returned {\"pending\": id} because the server took too long."), true, {
			{ TEXT("Id"), EParamType::Integer, true, TEXT("The pending id the tool returned.") } } },
		{ TEXT("connect"), TEXT("Client only: ask the server for a Live Debug View replicator now, so server views show before the first request."), false, {} }
	};
	return Definitions;
}

const ANSICHAR* HelpText = R"HELP(LIVE DEBUG VIEW SPEC LANGUAGE

add_view spec:
{
  "id": "nearby",                                   required; adding the same id replaces the view
  "select": { "class": "Pawn",                      actor or component class (U/A prefix and Blueprint _C suffix optional)
              "near": { "location": "$Viewer", "radius_m": 200 },   rows within radius_m of location, nearest first
                                                     ("near": "$Viewer" only orders nearest first; radius_m 0 = no limit)
              "name": "Bot",                         object name contains
              "where": "Health > 0",                 row filter expression
              "max": 200,                            cap on candidates (after near ordering, before sort)
              "viewer": true },                      alternative: the single row is the viewer
  "let": { "Move": "Components[CharacterMovementComponent]" },   named sub-expressions usable as identifiers
  "columns": [ { "name": "Dist", "expr": "$distance($Self, $Viewer)", "format": "%.1f m" } ],
  "sort": "Dist", "descending": false, "limit": 50, "rate_hz": 10,
  "views": [ ... ]
}
lets must come before what uses them; views/templates can use column names; unknown fields are errors.

views (each is evaluated per row, with $Self = the row):
  { "type": "table", "title": "...", "anchor": "TopRight|TopLeft|BottomRight|BottomLeft",
    "rules": [ { "column": "Health", "lt": 30, "color": "Red" } ] }          ops: lt le gt ge eq ne
  { "type": "label",   "text": "{Health|%.0f} hp  {Dist}", "center": "$Location", "offset_z": 120 }
  { "type": "line" | "arrow", "from": "$Location", "to": "Controller.GetFocusActor()" }
  { "type": "measure", "from": "$Viewer", "to": "$Self" }                  line plus distance label
  { "type": "sphere",  "center": "$Location", "radius": 50 }               cm
  { "type": "cone",    "origin": "$Location", "direction": "$Forward", "length": 1000, "half_angle": 45 }
  { "type": "rings",   "center": "$Location", "radii_m": [10, 50, 100] }
  { "type": "point",   "center": "$Location", "size": 12 }
  { "type": "capsule" }                                                    defaults to the row's CapsuleComponent; or center/radius/half_height/rotation
  { "type": "box" }                                                        defaults to the row's oriented bounds (volumes, combat zones);
                                                                           or center/extent (half size, cm)/rotation, e.g. "Zone.$BoundsCenter"
  Every shape view accepts "color" (expression giving a color name or #RRGGBB) and "thickness".
  Templates: {expr} or {Column Name}, with an optional printf format: {Health|%.0f}. {{ and }} are literal braces.

expressions:
  paths        Health   Controller.Pawn   Mesh.AnimScriptInstance.Speed   SensesConfig[0]   SensesConfig[AISenseConfig_Sight]
               Arr[i] also works on fixed-size arrays
  components   Components[CharacterMovementComponent].Velocity   (by class or component name)
  functions    GetFocusActor()   IsFalling()   const, no parameters (not BlueprintPure=false)
  builtins and $functions: see "expression_reference" in this reply (a builtin after a dot applies to that object)
  operators    + - * / == != < <= > >= && || ! ?:   (vectors support + - and * / by numbers; + concatenates only with a string)
  formats      %.1f  %d  flags/width (%+.1f %05.1f)  %% for a literal %
  literals     12.5  1.5e3  "text"  true false null
  null part-way along a path gives null (shown as "-") rather than an error.

add_tracker spec (stats over time, drawn as a live table with a TOTAL row):
{
  "id": "bot_accuracy",
  "select": { "class": "BP_EnemyBot_C" },  "let": { ... },
  "window_s": 10, "rate_hz": 30, "max_rows": 200,      window_s x rate_hz <= 6000; max_rows x metrics x window_s x rate_hz <= 4M
  "metrics": [
    { "name": "shots", "count": "change", "expr": "CurrentWeapon.GetLastFireTime()" },   count: change | rising | falling
    { "name": "dist",  "sample": "$distance($Self, $Viewer)", "format": "%.1f" },
    { "name": "moving", "history": "Controller.GetMoveStatus()", "keep": 8 }
  ],
  "computed": [ { "name": "per_shot", "expr": "shots_total > 0 ? dist_mean / shots_total : null" } ],
  "table": { "title": "...", "anchor": "TopLeft", "show": ["shots", "shots_rate", "dist_mean"], "rules": [...] }   or false
}
  count metric x:  x (count in window)  x_total  x_rate (per minute)  x_ago (seconds since last)  x_amount (sum of numeric change in window)
  sample metric x: x (latest)  x_min  x_mean  x_max  x_p95   (over the window)
  history metric x: x (current)  x_history ("A > B > C", oldest first, last `keep` values, not limited by the window)
                    x_changes (total)  x_ago (seconds in the current value); get_stats rows add _history.x = [{t, ago, value}]
  computed columns see every stat by name, plus earlier computed columns.
  Rows keep being sampled after leaving the selection until destroyed (dimmed = out of selection, silver = destroyed,
  stats kept). Past max_rows (default 2 x select.max, 200-2000) the oldest dead, then longest-unselected rows go.
  get_stats(id) returns every stat for every row plus totals. remove_view(id) and clear_views also remove trackers.

networked games:
  Talk to your own client's MCP server. When it is connected to a server running Live Debug View, every tool is forwarded
  to the server and waits for the reply, including while the client first asks the server for a replicator. A reply slower
  than 15 s returns {"pending": id} instead: collect it with debugview_get_response. Servers only accept players allowed
  cheats, and only while LiveDebugView.AllowClientRequests is on (the default). The server evaluates with full data (AI
  controllers included) and replicates drawing to you. Views and trackers you add this way are private to you, $Viewer is your
  pawn, and clear_views only removes yours. Set LiveDebugView.EvaluateOnClient 1 to evaluate on the client instead.
  At most 4 forwarded requests in flight per player; extra ones get a busy error. If a connect times out the client asks
  again with back-off (10 s doubling to 60 s); not_forwarded_because says when.

console commands (cheats, BugItGo, showdebug...): use the ConsoleToolset's RunConsoleCommand through call_tool:
  {"toolset_name": "ConsoleToolset.ConsoleToolset", "tool_name": "RunConsoleCommand", "arguments": {"command": "..."}},
  in the process you call; prefix "cheat " to send a cheat to the server.

operations: see "operations" in this reply (generated from the code); each one is the MCP tool debugview_<operation>.
)HELP";

TSharedPtr<FJsonObject> MakeReadOnlyAnnotations()
{
	const TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
	Annotations->SetBoolField(TEXT("readOnlyHint"), true);
	return Annotations;
}

FModelContextProtocolToolResult MakeToolResult(const FJsonObject& Response)
{
	bool bOk = true;
	Response.TryGetBoolField(TEXT("ok"), bOk);
	const FString Text = JsonToString(Response);
	return bOk ? UE::ModelContextProtocol::MakeTextResult(Text) : UE::ModelContextProtocol::MakeErrorResult(Text);
}

FModelContextProtocolToolResult MakeErrorToolResult(const FString& Message)
{
	return MakeToolResult(*MakeErrorResponse(Message));
}

TSharedPtr<FJsonObject> MakeInputSchema(const FToolDefinition& Definition)
{
	const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Required;
	for (const FParam& Param : Definition.Params)
	{
		const TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
		if (Param.Type == EParamType::JsonObject)
		{
			// JSON text is accepted as well as an object.
			TArray<TSharedPtr<FJsonValue>> Types;
			for (const TCHAR* Type : { TEXT("object"), TEXT("string") })
			{
				const TSharedRef<FJsonObject> TypeSchema = MakeShared<FJsonObject>();
				TypeSchema->SetStringField(TEXT("type"), Type);
				Types.Add(MakeShared<FJsonValueObject>(TypeSchema));
			}
			Property->SetArrayField(TEXT("anyOf"), Types);
		}
		else
		{
			Property->SetStringField(TEXT("type"), Param.Type == EParamType::Integer ? TEXT("integer") : TEXT("string"));
		}
		Property->SetStringField(TEXT("description"), Param.Description);
		Properties->SetObjectField(Param.Name, Property);
		if (Param.bRequired)
		{
			Required.Add(MakeShared<FJsonValueString>(Param.Name));
		}
	}

	const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetObjectField(TEXT("properties"), Properties);
	if (!Required.IsEmpty())
	{
		Schema->SetArrayField(TEXT("required"), Required);
	}
	return Schema;
}

/** The operation's parameters from the tool arguments, or null with OutError set when they don't fit the schema. */
TSharedPtr<FJsonObject> MakeOperationParams(const FToolDefinition& Definition, const TSharedPtr<FJsonObject>& Arguments, FString& OutError)
{
	const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
	for (const FParam& Param : Definition.Params)
	{
		const TSharedPtr<FJsonValue> Value = Arguments.IsValid() ? Arguments->TryGetField(Param.Name) : nullptr;
		if (!Value.IsValid() || Value->IsNull())
		{
			if (Param.bRequired)
			{
				OutError = FString::Printf(TEXT("Missing parameter '%s'"), Param.Name);
				return nullptr;
			}
			continue;
		}

		switch (Param.Type)
		{
		case EParamType::JsonObject:
			if (Value->Type == EJson::Object)
			{
				Params->SetStringField(Param.Name, JsonToString(*Value->AsObject()));
				continue;
			}
			if (Value->Type == EJson::String)
			{
				Params->SetStringField(Param.Name, Value->AsString());
				continue;
			}
			OutError = FString::Printf(TEXT("'%s' must be a JSON object"), Param.Name);
			return nullptr;

		case EParamType::Integer:
		{
			// TryGetNumber would round 1.5 and accept true, so ids are checked exactly.
			const bool bNumber = Value->Type == EJson::Number;
			const double Number = bNumber ? Value->AsNumber() : 0.0;
			if (bNumber && FMath::IsFinite(Number) && FMath::Floor(Number) == Number && Number >= MIN_int32 && Number <= MAX_int32)
			{
				Params->SetNumberField(Param.Name, Number);
				continue;
			}
			OutError = FString::Printf(TEXT("'%s' must be an integer"), Param.Name);
			return nullptr;
		}

		default:
		{
			if (Value->Type == EJson::String)
			{
				Params->SetStringField(Param.Name, Value->AsString());
				continue;
			}
			OutError = FString::Printf(TEXT("'%s' must be a string"), Param.Name);
			return nullptr;
		}
		}
	}
	return Params;
}

/** A tool call still waiting on the server: for a replicator (PendingId INDEX_NONE) or for the forwarded request's reply. */
struct FPendingCall
{
	FModelContextProtocolToolRequestId RequestId;
	TSharedPtr<FJsonObject> Params;
	IModelContextProtocolTool::FResultCallback OnComplete;
	int32 PendingId = INDEX_NONE;
	double GiveUpTime = 0.0;
	FTSTicker::FDelegateHandle TickerHandle;

	/** The world's subsystem when the call began; retries and polls never move to another world. */
	TWeakObjectPtr<ULiveDebugViewSubsystem> Subsystem;
};

/** Pending ids handed to MCP sessions, oldest first, so get_response only collects a reply for the session it belongs to. */
TArray<TPair<int32, FString>> PendingIdSessions;

/** About as many as the subsystem keeps uncollected replies for. */
constexpr int32 MaxPendingIdSessions = 64;

int32 GetPendingIdParam(const FJsonObject& Params)
{
	int32 PendingId = INDEX_NONE;
	Params.TryGetNumberField(TEXT("Id"), PendingId);
	return PendingId;
}

const FString* FindPendingIdSession(int32 PendingId)
{
	const TPair<int32, FString>* Found = PendingIdSessions.FindByPredicate([PendingId](const TPair<int32, FString>& Entry) { return Entry.Key == PendingId; });
	return Found != nullptr ? &Found->Value : nullptr;
}

class FOperationTool final : public IModelContextProtocolTool
{
public:
	explicit FOperationTool(const FToolDefinition& InDefinition)
		: Definition(InDefinition)
	{
	}

	virtual ~FOperationTool() override
	{
		CancelPendingCalls();
	}

	/** Completes every waiting call with an error and removes its ticker, so nothing calls back into this module later. */
	void CancelPendingCalls()
	{
		const TArray<TSharedRef<FPendingCall>> Calls = MoveTemp(PendingCalls);
		for (const TSharedRef<FPendingCall>& Call : Calls)
		{
			FTSTicker::RemoveTicker(Call->TickerHandle);
			Call->OnComplete(MakeErrorToolResult(TEXT("Live Debug View tools were unregistered before the server replied")));
		}
	}

	virtual FString GetName() const override
	{
		return FString(ToolPrefix) + Definition.Operation;
	}

	virtual FString GetDescription() const override
	{
		return Definition.Description;
	}

	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
	{
		return MakeInputSchema(Definition);
	}

	virtual TSharedPtr<FJsonObject> GetAnnotations() const override
	{
		return Definition.bReadOnly ? MakeReadOnlyAnnotations() : nullptr;
	}

	using IModelContextProtocolTool::RunAsync;

	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Arguments, const FResultCallback& OnComplete) override
	{
		FString Error;
		const TSharedPtr<FJsonObject> Params = MakeOperationParams(Definition, Arguments, Error);
		if (!Params.IsValid())
		{
			OnComplete(MakeErrorToolResult(Error));
			return;
		}

		if (IsGetResponse())
		{
			const FString* Owner = FindPendingIdSession(GetPendingIdParam(*Params));
			if (Owner != nullptr && *Owner != RequestId.SessionId)
			{
				OnComplete(MakeErrorToolResult(TEXT("That pending reply belongs to another MCP session")));
				return;
			}
		}

		const TSharedRef<FPendingCall> Call = MakeShared<FPendingCall>();
		Call->RequestId = RequestId;
		Call->Params = Params;
		Call->OnComplete = OnComplete;
		Call->GiveUpTime = FPlatformTime::Seconds() + ForwardedReplyWaitSeconds;
		Call->Subsystem = ULiveDebugViewSubsystem::FindAuthoritative(nullptr);
		if (!Call->Subsystem.IsValid())
		{
			OnComplete(MakeErrorToolResult(NoWorldMessage));
			return;
		}
		if (Step(*Call))
		{
			return;
		}

		PendingCalls.Add(Call);
		Call->TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(StaticCastSharedRef<FOperationTool>(AsShared()), &FOperationTool::TickPendingCall, Call),
			PollIntervalSeconds);
	}

	virtual void CancelAsync(const FModelContextProtocolToolRequestId& RequestId) override
	{
		const int32 Index = PendingCalls.IndexOfByPredicate([&RequestId](const TSharedRef<FPendingCall>& Call) { return Call->RequestId == RequestId; });
		if (Index == INDEX_NONE)
		{
			return;
		}
		// A forwarded reply that arrives later is left for the subsystem to expire.
		const TSharedRef<FPendingCall> Call = PendingCalls[Index];
		PendingCalls.RemoveAt(Index);
		FTSTicker::RemoveTicker(Call->TickerHandle);
		Call->OnComplete(MakeErrorToolResult(TEXT("Cancelled")));
	}

private:
	bool TickPendingCall(float DeltaTime, TSharedRef<FPendingCall> Call)
	{
		// A modal or slow task can pump the core ticker; the MCP server holds tool work back then too.
		if (IsExecutionBlocked())
		{
			return true;
		}
		if (!Step(*Call))
		{
			return true;
		}
		PendingCalls.Remove(Call);
		return false;
	}

	/** Matches the MCP server's own modal and slow-task check (FModelContextProtocolServer::IsExecutionBlockedByModalOrSlowTask). */
	static bool IsExecutionBlocked()
	{
		const bool bInEditorSlowTask = GIsEditor && !IsRunningCommandlet() && FSlowTask::IsInSlowTask();
		const bool bInModal = FSlateApplication::IsInitialized() && FSlateApplication::Get().GetActiveModalWindow().IsValid();
		return bInEditorSlowTask || bInModal;
	}

	bool IsGetResponse() const
	{
		return FCString::Strcmp(Definition.Operation, TEXT("get_response")) == 0;
	}

	/** Submits the call, or polls for its forwarded reply; true once OnComplete has been called. */
	bool Step(FPendingCall& Call) const
	{
		using EStatus = ULiveDebugViewSubsystem::FSubmitResult::EStatus;

		ULiveDebugViewSubsystem* Subsystem = Call.Subsystem.Get();
		if (Subsystem == nullptr)
		{
			Call.OnComplete(MakeErrorToolResult(WorldGoneMessage));
			return true;
		}

		ULiveDebugViewSubsystem::FSubmitResult Result;
		if (Call.PendingId == INDEX_NONE)
		{
			Result = Subsystem->Submit(Definition.Operation, *Call.Params);
		}
		else
		{
			const TSharedRef<FJsonObject> ResponseParams = MakeShared<FJsonObject>();
			ResponseParams->SetNumberField(TEXT("Id"), Call.PendingId);
			Result = Subsystem->Submit(TEXT("get_response"), *ResponseParams);
		}

		if (Result.Status == EStatus::Done)
		{
			if (IsGetResponse())
			{
				const int32 CollectedId = GetPendingIdParam(*Call.Params);
				PendingIdSessions.RemoveAll([CollectedId](const TPair<int32, FString>& Entry) { return Entry.Key == CollectedId; });
			}
			Call.OnComplete(MakeToolResult(*Result.Response));
			return true;
		}
		if (Result.Status == EStatus::Pending)
		{
			Call.PendingId = Result.PendingId;
		}
		if (FPlatformTime::Seconds() < Call.GiveUpTime)
		{
			return false;
		}

		if (Call.PendingId == INDEX_NONE)
		{
			Call.OnComplete(MakeToolResult(*Result.Response));
			return true;
		}
		PendingIdSessions.Emplace(Call.PendingId, Call.RequestId.SessionId);
		if (PendingIdSessions.Num() > MaxPendingIdSessions)
		{
			PendingIdSessions.RemoveAt(0);
		}
		const TSharedRef<FJsonObject> Pending = MakeShared<FJsonObject>();
		Pending->SetBoolField(TEXT("ok"), true);
		Pending->SetNumberField(TEXT("pending"), Call.PendingId);
		Pending->SetStringField(TEXT("note"), FString::Printf(TEXT("The server hasn't replied within %.0f s; collect the reply with debugview_get_response"), ForwardedReplyWaitSeconds));
		Call.OnComplete(MakeToolResult(*Pending));
		return true;
	}

	const FToolDefinition& Definition;
	TArray<TSharedRef<FPendingCall>> PendingCalls;
};

/** Operation tools MakeTools created, so the module can cancel their calls on shutdown. Game thread only. */
TArray<TWeakPtr<FOperationTool>> OperationTools;

class FHelpTool final : public IModelContextProtocolTool
{
public:
	virtual FString GetName() const override
	{
		return FString(ToolPrefix) + TEXT("help");
	}

	virtual FString GetDescription() const override
	{
		return TEXT("Live Debug View spec language reference: selectors, expressions, builtins, functions, view types and trackers. Read it before writing specs.");
	}

	virtual TSharedPtr<FJsonObject> GetAnnotations() const override
	{
		return MakeReadOnlyAnnotations();
	}

	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
	{
		const TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
		Response->SetBoolField(TEXT("ok"), true);
		Response->SetStringField(TEXT("reference"), FString(HelpText));
		// Generated from the expression function registry and the operations table, so they always match the code.
		Response->SetStringField(TEXT("expression_reference"), GetExpressionReference());
		TArray<TSharedPtr<FJsonValue>> Operations;
		for (const ULiveDebugViewSubsystem::FOperationInfo& Operation : ULiveDebugViewSubsystem::GetOperations())
		{
			Operations.Add(MakeShared<FJsonValueString>(Operation.Usage));
		}
		Response->SetArrayField(TEXT("operations"), Operations);
		return MakeToolResult(*Response);
	}
};

} // namespace UE::LiveDebugView::Mcp::Private

TArray<TSharedRef<IModelContextProtocolTool>> UE::LiveDebugView::Mcp::MakeTools()
{
	using namespace UE::LiveDebugView::Mcp::Private;

	TArray<TSharedRef<IModelContextProtocolTool>> Tools;
	Tools.Add(MakeShared<FHelpTool>());
	OperationTools.RemoveAll([](const TWeakPtr<FOperationTool>& Tool) { return !Tool.IsValid(); });
	for (const FToolDefinition& Definition : GetToolDefinitions())
	{
		const TSharedRef<FOperationTool> Tool = MakeShared<FOperationTool>(Definition);
		OperationTools.Add(Tool);
		Tools.Add(Tool);
	}
	return Tools;
}

void UE::LiveDebugView::Mcp::CancelPendingCalls()
{
	using namespace UE::LiveDebugView::Mcp::Private;

	for (const TWeakPtr<FOperationTool>& WeakTool : OperationTools)
	{
		if (const TSharedPtr<FOperationTool> Tool = WeakTool.Pin())
		{
			Tool->CancelPendingCalls();
		}
	}
	OperationTools.Reset();
}

FString UE::LiveDebugView::Mcp::GetInstructions()
{
	return TEXT("Live Debug View (debugview_* tools) draws reflection-driven debug views in the running game: world shapes, labels and ")
		TEXT("on-screen tables over actors' properties, plus trackers that count events and sample values over time. Call debugview_help ")
		TEXT("for the spec language, then debugview_find_actors and debugview_describe_actor to discover what to show.");
}
