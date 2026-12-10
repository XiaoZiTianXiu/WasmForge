// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasDebugState.h"

#include "Dom/JsonObject.h"
#include "Framework/Application/SlateApplication.h"
#include "GraphEditor.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasFaceLayout.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasImageLoadQueue.h"
#include "UnrealCanvasLiveMediaBudget.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasNodeRunState.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "SGraphPanel.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Widgets/SUnrealCanvasNode.h"
#include "Widgets/SWindow.h"

namespace UnrealCanvasDebugState
{

namespace
{
	int32 GDebugState = 0;
	FAutoConsoleVariableRef CVarDebugState(
		TEXT("UnrealCanvas.DebugState"),
		GDebugState,
		TEXT("Write the Unreal Canvas editor's on-screen state to <ProjectSaved>/UnrealCanvas/state.jsonl, one JSON\n")
		TEXT("object per state change. For UI test harnesses: it answers which canvas is open, at what\n")
		TEXT("depth and zoom, and which nodes are inside the viewport -- none of which a Slate widget\n")
		TEXT("mirror can be asked. 0 = off (default), 1 = on. Also enabled by -UnrealCanvasDebugState."));

	/** Line counter, so a reader can tell a missing line from an unchanged state. */
	int32 GSequence = 0;

	/** The last payload written per channel, for EmitIfChanged. Keyed by channel name; one entry per
	 *  surface, so this never grows with time. */
	TMap<FString, FString> GLastByChannel;

	FString Serialize(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	void SetRect(const TSharedRef<FJsonObject>& Out, const FString& Key, const FVector2D& Position, const FVector2D& Size)
	{
		const TSharedRef<FJsonObject> Rect = MakeShared<FJsonObject>();
		Rect->SetNumberField(TEXT("x"), FMath::RoundToDouble(Position.X));
		Rect->SetNumberField(TEXT("y"), FMath::RoundToDouble(Position.Y));
		Rect->SetNumberField(TEXT("w"), FMath::RoundToDouble(Size.X));
		Rect->SetNumberField(TEXT("h"), FMath::RoundToDouble(Size.Y));
		Out->SetObjectField(Key, Rect);
	}

	/** Every SGraphPanel child is an SNode; the panel's own children accessors are the only way in. */
	void CollectNodeWidgets(FChildren* Children, TArray<TSharedRef<SNodePanel::SNode>>& Out)
	{
		if (!Children)
		{
			return;
		}
		Out.Reserve(Out.Num() + Children->Num());
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			Out.Add(StaticCastSharedRef<SNodePanel::SNode>(Children->GetChildAt(Index)));
		}
	}
}

bool IsEnabled()
{
	// The command-line switch is read once: it cannot change, and IsEnabled is called from a timer.
	static const bool bFromCommandLine = FParse::Param(FCommandLine::Get(), TEXT("UnrealCanvasDebugState"));
	return GDebugState != 0 || bFromCommandLine;
}

FString FilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvas"), TEXT("state.jsonl"));
}

void Emit(const FString& Channel, const FString& Event, const TSharedRef<FJsonObject>& State)
{
	if (!IsEnabled())
	{
		return;
	}

	const FString Path = FilePath();

	// Start each session with an empty file, and say where it is. A harness reads the tail to learn the
	// current state, so yesterday's tail is worse than no file: it answers confidently and wrongly.
	static bool bStarted = false;
	if (!bStarted)
	{
		bStarted = true;
		IFileManager::Get().Delete(*Path, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		UE_LOGF(LogUnrealCanvasGraphEditor, Log, "Unreal Canvas debug state -> %ls", *Path);
	}

	const TSharedRef<FJsonObject> Line = MakeShared<FJsonObject>();
	// Which surface this line describes. Two channels already interleave in this one file, and a reader
	// that takes the tail without asking gets whichever one moved last -- see the header.
	Line->SetStringField(TEXT("channel"), Channel);
	Line->SetStringField(TEXT("event"), Event);
	Line->SetNumberField(TEXT("seq"), ++GSequence);
	Line->SetStringField(TEXT("t"), FDateTime::UtcNow().ToIso8601());
	// Which editor wrote this, so a reader can tell a stale file from an idle one.
	//
	// The delete above only fires once something is emitted, which means it does nothing at all in the
	// case that actually bit: an editor launched *without* the channel on leaves yesterday's file
	// untouched, and a harness that tests for "file exists and parses" then asserts against a dead
	// session with total confidence. There is no timestamp threshold that closes this either -- the
	// channel emits on change, so a live editor sitting still is legitimately silent for minutes. The
	// process id is the one fact that separates the two: the harness asks the OS whether the writer is
	// still alive, and gets a real answer in both directions.
	Line->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : State->Values)
	{
		Line->SetField(Field.Key, Field.Value);
	}

	FFileHelper::SaveStringToFile(Serialize(Line) + LINE_TERMINATOR, *Path,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
}

bool EmitIfChanged(const FString& Channel, const FString& Event, const TSharedRef<FJsonObject>& State)
{
	if (!IsEnabled())
	{
		return false;
	}

	const FString Payload = Serialize(State);
	if (const FString* Last = GLastByChannel.Find(Channel); Last && *Last == Payload)
	{
		return false;
	}

	GLastByChannel.Add(Channel, Payload);
	Emit(Channel, Event, State);
	return true;
}

TSharedRef<FJsonObject> DescribeGraph(const TSharedPtr<SGraphEditor>& GraphEditor)
{
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();

	SGraphPanel* Panel = GraphEditor.IsValid() ? GraphEditor->GetGraphPanel() : nullptr;
	if (!Panel)
	{
		Out->SetBoolField(TEXT("graph"), false);
		return Out;
	}
	Out->SetBoolField(TEXT("graph"), true);

	const FGeometry& PanelGeometry = Panel->GetTickSpaceGeometry();
	const FVector2D PanelPosition(PanelGeometry.GetAbsolutePosition());
	const FVector2D PanelSize(PanelGeometry.GetAbsoluteSize());

	const TSharedRef<FJsonObject> View = MakeShared<FJsonObject>();
	View->SetNumberField(TEXT("zoom"), Panel->GetZoomAmount());
	View->SetStringField(TEXT("zoomText"), Panel->GetZoomText().ToString());
	const FVector2D Offset(Panel->GetViewOffset());
	View->SetNumberField(TEXT("offsetX"), Offset.X);
	View->SetNumberField(TEXT("offsetY"), Offset.Y);
	SetRect(View, TEXT("rect"), PanelPosition, PanelSize);
	Out->SetObjectField(TEXT("view"), View);

	// The panel's own culling list. A node absent from it is not drawn this frame, which is the same
	// condition that makes it unclickable and absent from a widget mirror -- so this, and not a
	// recomputed intersection, is the fact a harness needs.
	TArray<TSharedRef<SNodePanel::SNode>> Visible;
	CollectNodeWidgets(Panel->GetVisibleChildren(), Visible);
	TSet<const SWidget*> InView;
	InView.Reserve(Visible.Num());
	for (const TSharedRef<SNodePanel::SNode>& Node : Visible)
	{
		InView.Add(&Node.Get());
	}

	const FGraphPanelSelectionSet Selection = GraphEditor->GetSelectedNodes();

	TArray<TSharedRef<SNodePanel::SNode>> All;
	CollectNodeWidgets(Panel->GetManagedChildren(), All);

	TArray<TSharedPtr<FJsonValue>> Nodes;
	Nodes.Reserve(All.Num());
	int32 InViewCount = 0;

	for (const TSharedRef<SNodePanel::SNode>& Widget : All)
	{
		UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Widget->GetObjectBeingDisplayed());
		if (!Node)
		{
			continue;
		}

		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("id"), Node->GetUnrealCanvasNodeId());
		Entry->SetStringField(TEXT("kind"), Node->GetUnrealCanvasKind().ToString());
		Entry->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		if (Node->IsUnknownKind())
		{
			Entry->SetBoolField(TEXT("unknownKind"), true);
		}

		SetRect(Entry, TEXT("doc"), FVector2D(Node->NodePosX, Node->NodePosY),
			FVector2D(Node->NodeWidth, Node->NodeHeight));

		const FGeometry& NodeGeometry = Widget->GetTickSpaceGeometry();
		SetRect(Entry, TEXT("screen"), FVector2D(NodeGeometry.GetAbsolutePosition()),
			FVector2D(NodeGeometry.GetAbsoluteSize()));

		// The two numbers that decide where a drag on this node LANDS, in the node's own local units:
		// the strip that moves it, and the band around the edge that resizes it instead. Published
		// because a driver that guesses them silently gets the other gesture -- an 8px-from-the-top aim
		// is inside a 10-unit border, so a harness "moving" a node was resizing it and asserting on the
		// result. Cast is safe by construction: the widget for a UUnrealCanvasBoardGraphNode is an SUnrealCanvasNode.
		const TSharedRef<SUnrealCanvasNode> UnrealCanvasWidget = StaticCastSharedRef<SUnrealCanvasNode>(Widget);
		Entry->SetNumberField(TEXT("titleH"), UnrealCanvasWidget->GetPublishedTitleBarHeight());
		Entry->SetNumberField(TEXT("resizeBorder"), UnrealCanvasWidget->GetPublishedResizeBorder());

		const bool bInView = InView.Contains(&Widget.Get());
		Entry->SetBoolField(TEXT("inView"), bInView);
		InViewCount += bInView ? 1 : 0;

		if (Selection.Contains(Node))
		{
			Entry->SetBoolField(TEXT("selected"), true);
		}

		// Pin counts rather than the pins themselves: 37 nodes' worth of pin objects would bury the
		// answer this file exists to give, and the details panel already describes the selected node's
		// pins one at a time.
		int32 Wired = 0;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			Wired += Pin && Pin->LinkedTo.Num() > 0 ? 1 : 0;
		}
		Entry->SetNumberField(TEXT("pins"), Node->Pins.Num());
		Entry->SetNumberField(TEXT("pinsWired"), Wired);

		const TArray<FUnrealCanvasVersionRef> Versions = FUnrealCanvasNodeResult::ListVersions(Node->GetNodeJson());
		Entry->SetNumberField(TEXT("versions"), Versions.Num());

		if (const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(Node->GetNodeJson()); Face.IsValid())
		{
			Entry->SetBoolField(TEXT("face"), true);
		}

		// ── What the body drew ───────────────────────────────────────────────
		// The one question a widget mirror cannot answer: a body still decoding, a body no viewer
		// claimed and a node that has never run all look like the same empty box from outside. This is
		// the node's own account of its last build (see FUnrealCanvasNodeBodyReport) rather than a second
		// evaluation of the presentation rules here, which would agree with the real one only until one
		// of the two was touched.
		//
		// The static cast is sound because the object cast above already succeeded: our panel factory is
		// the only one that claims a UUnrealCanvasBoardGraphNode, and every other graph factory casts to its
		// own node class first, exactly as this does.
		const FUnrealCanvasNodeBodyReport& Body = StaticCastSharedRef<SUnrealCanvasNode>(Widget)->GetBodyReport();
		if (Body.bResolved)
		{
			// Empty string when nothing drew, and present either way: "nothing drew" is the exact value
			// a display sweep is counting, so it is the one value that must not be expressed by the
			// field being absent. An absent `body` means the body was never built at all.
			Entry->SetStringField(TEXT("body"), Body.Factory.IsNone() ? FString() : Body.Factory.ToString());
			if (!Body.Reason.IsEmpty())
			{
				Entry->SetStringField(TEXT("bodyReason"), Body.Reason.ToString());
			}
			if (!Body.OutputType.IsEmpty())
			{
				Entry->SetStringField(TEXT("bodyType"), Body.OutputType);
			}
			if (!Body.Extension.IsEmpty())
			{
				Entry->SetStringField(TEXT("bodyExt"), Body.Extension);
			}
			// Only on a container. "The subgraph drew an image" and "the subgraph drew ITS OWN image"
			// are different facts and only the first proves the display walk works, so the sweep has to
			// be able to tell them apart -- without these it would score a container showing a stale
			// snapshot as a success.
			if (!Body.DisplayCanvasId.IsEmpty())
			{
				Entry->SetStringField(TEXT("displayCanvas"), Body.DisplayCanvasId);
			}
			// Independent of the canvas above, because the two container modes set different halves: a
			// resolved container names the inner node it is speaking for, while a summary grid names the
			// child canvas and no single node -- it is speaking for up to six of them.
			if (!Body.DisplayNodeId.IsEmpty())
			{
				Entry->SetStringField(TEXT("displayNode"), Body.DisplayNodeId);
			}
		}

		// ── Run state ────────────────────────────────────────────────────────
		// `status` always, so the field's absence never has to be interpreted; everything else only
		// when it is true or set, so an idle canvas -- which is every canvas in the corpus -- reads
		// exactly as it did before this existed.
		//
		// **No elapsed time here, deliberately.** This channel emits on change (EmitIfChanged), and a
		// field that counts seconds changes every time it is sampled: publishing it would turn a
		// quiet log into one line per tick forever, and drown the transitions the file exists to
		// record. `runStartedAt` is the same information, and it holds still.
		const FUnrealCanvasNodeRunState RunState = Node->GetRunState();
		Entry->SetStringField(TEXT("status"), RunState.StatusText());
		if (RunState.IsRunning())
		{
			Entry->SetBoolField(TEXT("running"), true);
		}
		if (Node->IsChildRunning())
		{
			// The container's own answer to "is something happening in there", which is a different
			// fact from its status and is the one a harness cannot derive: the child canvas is not
			// loaded, so nothing else in this file mentions it.
			Entry->SetBoolField(TEXT("childRunning"), true);
		}
		if (const double StartedAt = Node->GetEffectiveRunStartedAtMs(); StartedAt > 0.0)
		{
			Entry->SetNumberField(TEXT("runStartedAt"), StartedAt);
		}
		if (RunState.IsRunning() && RunState.Progress.IsSet())
		{
			Entry->SetNumberField(TEXT("progress"), RunState.Progress.GetValue());
		}
		if (!RunState.StatusMessage.IsEmpty())
		{
			Entry->SetStringField(TEXT("statusMessage"), RunState.StatusMessage);
		}
		if (!RunState.ErrorMessage.IsEmpty())
		{
			Entry->SetStringField(TEXT("error"), RunState.ErrorMessage);
		}

		Nodes.Add(MakeShared<FJsonValueObject>(Entry));
	}

	Out->SetNumberField(TEXT("nodeCount"), Nodes.Num());
	Out->SetNumberField(TEXT("nodesInView"), InViewCount);
	Out->SetNumberField(TEXT("selectionCount"), Selection.Num());
	Out->SetArrayField(TEXT("nodes"), Nodes);
	return Out;
}

TSharedRef<FJsonObject> DescribeSurface(const TSharedPtr<const SWidget>& Widget)
{
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	if (!Widget.IsValid() || !FSlateApplication::IsInitialized())
	{
		return Out;
	}

	const FGeometry& Geometry = Widget->GetTickSpaceGeometry();
	SetRect(Out, TEXT("rect"), FVector2D(Geometry.GetAbsolutePosition()), FVector2D(Geometry.GetAbsoluteSize()));

	// FindWidgetWindow takes a non-const ref; the search only reads, so the const_cast is confined here
	// rather than forcing every caller to hand over a mutable widget for a read-only question.
	const TSharedRef<SWidget> Mutable = ConstCastSharedRef<SWidget>(Widget.ToSharedRef());
	if (const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Mutable))
	{
		const TSharedRef<FJsonObject> WindowJson = MakeShared<FJsonObject>();
		WindowJson->SetStringField(TEXT("title"), Window->GetTitle().ToString());
		SetRect(WindowJson, TEXT("rect"), FVector2D(Window->GetPositionInScreen()),
			FVector2D(Window->GetSizeInScreen()));
		SetRect(WindowJson, TEXT("client"), FVector2D(Window->GetPositionInScreen()),
			FVector2D(Window->GetClientSizeInScreen()));
		Out->SetObjectField(TEXT("window"), WindowJson);
	}

	return Out;
}

TSharedRef<FJsonObject> DescribeLiveMediaPool()
{
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();

	const FUnrealCanvasLiveMediaBudget& Budget = FUnrealCanvasLiveMediaBudget::Get();

	// Published before the empty check, and only when raised. A floor is the one thing that makes an
	// *empty* pool meaningful rather than merely quiet: without it, "no decoders are running" reads as a
	// canvas with no videos, when in fact a maximized viewer has told them all to stand down. Omitted at
	// zero because the common case should not carry a field whose only value is `0`.
	const int32 Floor = Budget.GetPriorityFloor();
	if (Floor > 0)
	{
		Out->SetNumberField(TEXT("floor"), Floor);
	}

	const TArray<FUnrealCanvasLiveMediaReport> Reports = Budget.ReportHolders();
	if (Reports.Num() == 0)
	{
		return Out;
	}

	Out->SetNumberField(TEXT("max"), FUnrealCanvasLiveMediaBudget::GetMaxConcurrent());
	Out->SetNumberField(TEXT("granted"), Reports.Num());

	TArray<TSharedPtr<FJsonValue>> Holders;
	Holders.Reserve(Reports.Num());
	for (const FUnrealCanvasLiveMediaReport& Report : Reports)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("kind"), Report.Kind);
		Entry->SetStringField(TEXT("source"), Report.Source);
		Entry->SetStringField(TEXT("node"), Report.Node);
		Entry->SetStringField(TEXT("state"), Report.State);

		// Only when the viewer has something to say. Written unconditionally these would put two empty
		// strings on every video holder for the rest of the session -- noise in a channel whose value is
		// that a line means something changed.
		if (!Report.Content.IsEmpty())
		{
			Entry->SetStringField(TEXT("content"), Report.Content);
		}
		if (!Report.Asset.IsEmpty())
		{
			Entry->SetStringField(TEXT("asset"), Report.Asset);
		}

		Entry->SetBoolField(TEXT("playing"), Report.bPlaying);
		// What it was asked for, beside what it is doing. A reader that only has `playing` cannot tell a
		// tile that autoplays from a tile whose decoder ignores `Pause()`, and those are bugs in
		// different layers -- one in this editor, one in the media framework.
		Entry->SetBoolField(TEXT("wantsPlaying"), Report.bIntendedPlaying);
		Entry->SetNumberField(TEXT("rate"), Report.Rate);
		Entry->SetNumberField(TEXT("priority"), Report.Priority);

		// Rounded to whole percent. Unrounded, a paused player's position jitters in the last decimals
		// and EmitIfChanged reports a change on every poll of a video that is not moving -- the exact
		// firehose the change gate exists to prevent. A playing video still writes a line per poll,
		// which is the point: "did it advance" is the assertion, and only a series can answer it.
		Entry->SetNumberField(TEXT("progress"), FMath::RoundToDouble(Report.Progress * 100.0) / 100.0);

		// Only while there IS an outstanding request, and rounded the same way. Written unconditionally it
		// would be -1 on every holder forever; written like this, its mere presence says "this viewer is
		// still trying to get somewhere", which is the difference between a slow seek and a lost one.
		if (Report.IntendedProgress >= 0.f)
		{
			Entry->SetNumberField(
				TEXT("wantsProgress"), FMath::RoundToDouble(Report.IntendedProgress * 100.0) / 100.0);
		}

		Holders.Add(MakeShared<FJsonValueObject>(Entry));
	}

	// Sorted by what identifies a holder rather than by grant order: the pool's order changes when a
	// slot is evicted and re-granted, which would emit as a change even though the same viewers are
	// running the same files. Same reason `runs` is sorted. The node is part of the key because the
	// filename is not unique -- two tiles showing two nodes' results are commonly both `original.mp4`,
	// and a key that cannot separate them puts their order back at the mercy of the pool's.
	const auto SortKey = [](const TSharedPtr<FJsonValue>& V)
	{
		const TSharedPtr<FJsonObject>& O = V->AsObject();
		return O->GetStringField(TEXT("kind")) + O->GetStringField(TEXT("node")) + O->GetStringField(TEXT("source"));
	};
	Holders.Sort([&SortKey](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		return SortKey(A) < SortKey(B);
	});

	Out->SetArrayField(TEXT("holders"), Holders);
	return Out;
}

TSharedRef<FJsonObject> DescribeImageLoadQueue()
{
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();

	const FUnrealCanvasImageLoadStatus Status = FUnrealCanvasImageLoadQueue::Get().GetStatus();
	if (!Status.IsBusy())
	{
		return Out;
	}

	// `done`/`total` are the readout's own two numbers, published as it draws them so a check can
	// assert the text against the state rather than against a second computation of the same thing.
	Out->SetNumberField(TEXT("done"), Status.Done);
	Out->SetNumberField(TEXT("total"), Status.Total);

	// The split beneath them, which the user is not shown and a check needs: `pending` at the cap with
	// `inFlight` stuck is a starved queue, while `pending` falling steadily is simply a big canvas.
	Out->SetNumberField(TEXT("inFlight"), Status.InFlight);
	Out->SetNumberField(TEXT("pending"), Status.Pending);
	Out->SetNumberField(TEXT("max"), FUnrealCanvasImageLoadQueue::Get().GetMaxConcurrent());
	return Out;
}

} // namespace UnrealCanvasDebugState
