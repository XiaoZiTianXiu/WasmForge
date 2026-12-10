// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAssetDragWatch.h"

#include "AssetRegistry/AssetData.h"
#include "AssetSelection.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Input/DragAndDrop.h"
#include "JsonDomBuilder.h"
#include "Misc/DateTime.h"
#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolToolResults.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Styling/AppStyle.h"
#include "UnrealCanvasBackgroundThrottle.h"
#include "UnrealCanvasBridgeModule.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#define LOCTEXT_NAMESPACE "UnrealCanvasAssetDragWatch"

namespace UE::UnrealCanvasBridge::AssetDragWatch
{
	/** A held call is answered after this long with no drop, so a page that went away holds nothing for long. */
	constexpr double HoldSeconds = 20.0;
	/** A process that has not asked for this long has stopped watching. */
	constexpr double ForgetSeconds = 30.0;
	/** Between one answer and the next call a process still watches for this long: its drags are labelled and taken. */
	constexpr double BetweenCallsSeconds = 2.0;
	/** A drop not read by then is dropped: longer than a page whose answer was lost takes to ask again (its wait for the
	 *  answer, its longest wait between calls after failures, and a reconnect). */
	constexpr double DropKeepSeconds = 120.0;
	/** How long after a drop this editor keeps its full rate in the background: past the App's export of the assets. */
	constexpr double ExportFullRateSeconds = 30.0;

	struct FDrop
	{
		uint64 Seq = 0;
		double At = 0.0;
		FVector2D Point = FVector2D::ZeroVector;
		TArray<FAssetData> Assets;
	};

	struct FHeldCall
	{
		FModelContextProtocolToolRequestId RequestId;
		IModelContextProtocolTool::FResultCallback OnComplete;
		double Since = 0.0;
		/** The seq the call said it had read. */
		uint64 After = 0;
	};

	/** A process watching for drags: Unreal Canvas App's. */
	struct FWatcher
	{
		TArray<FString> Classes;
		double LastAsked = 0.0;
		TOptional<FHeldCall> Held;
		TArray<FDrop> Drops;
	};

	TMap<uint32, FWatcher> GWatchers;
	uint64 GLastSeq = 0;
	/** Set once the module shuts down: a call still queued then is refused, not held. */
	bool bGShutDown = false;
	FTSTicker::FDelegateHandle GTicker;
	TSharedPtr<IInputProcessor> GReleaseWatch;
	/** The drag whose label says what the App would do with it, and the label it was given. */
	TWeakPtr<FDecoratedDragDropOp> GLabelled;
	FText GLabel;

	/** The process whose window is on top at Point, in desktop pixels; 0 where there is none, or where this platform
	 *  cannot tell. */
	uint32 ProcessAt(const FVector2D& Point)
	{
#if PLATFORM_WINDOWS
		const POINT ScreenPoint{ static_cast<LONG>(Point.X), static_cast<LONG>(Point.Y) };
		DWORD ProcessId = 0;
		if (const HWND Window = ::WindowFromPoint(ScreenPoint))
		{
			::GetWindowThreadProcessId(Window, &ProcessId);
		}
		return ProcessId;
#else
		return 0;
#endif
	}

	/**
	 * Brings the window at Point to the front: its program was just dropped on, and one in the background runs a few
	 * ticks a second (Use Less CPU when in Background), so it would take the drop slowly and show nothing meanwhile. This
	 * editor may, as the program the user's input last went to. On the next tick, once Slate has ended the drag.
	 */
	void BringToFront(const FVector2D& Point)
	{
#if PLATFORM_WINDOWS
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Point](float) -> bool
		{
			const POINT ScreenPoint{ static_cast<LONG>(Point.X), static_cast<LONG>(Point.Y) };
			if (const HWND Window = ::WindowFromPoint(ScreenPoint))
			{
				::SetForegroundWindow(::GetAncestor(Window, GA_ROOT));
			}
			return false;
		}));
#endif
	}

	/** The assets of the Slate drag in progress; none when there is no drag, or it carries none. */
	TArray<FAssetData> DraggedAssets()
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().IsDragDropping())
		{
			return {};
		}
		const TSharedPtr<FDragDropOperation> Operation = FSlateApplication::Get().GetDragDroppingContent();
		if (!Operation.IsValid() || Operation->IsExternalOperation())
		{
			return {};
		}
		return AssetUtil::ExtractAssetDataFromDrag(Operation);
	}

	bool TakesAny(const FWatcher& Watcher, const TArray<FAssetData>& Assets)
	{
		return Assets.ContainsByPredicate([&Watcher](const FAssetData& Asset)
		{
			return Watcher.Classes.Contains(Asset.AssetClassPath.ToString());
		});
	}

	/** Puts back the label of the drag this labelled, unless a widget of this editor has given it its own since. */
	void Unlabel()
	{
		if (const TSharedPtr<FDecoratedDragDropOp> Decorated = GLabelled.Pin())
		{
			if (Decorated->CurrentHoverText.IdenticalTo(GLabel))
			{
				Decorated->ResetToDefaultToolTip();
			}
		}
		GLabelled.Reset();
		GLabel = FText::GetEmpty();
	}

	void Label(const FWatcher& Watcher, const TArray<FAssetData>& Assets)
	{
		const TSharedPtr<FDragDropOperation> Operation = FSlateApplication::Get().GetDragDroppingContent();
		if (!Operation.IsValid() || !Operation->IsOfType<FDecoratedDragDropOp>())
		{
			return;
		}
		const TSharedPtr<FDecoratedDragDropOp> Decorated = StaticCastSharedPtr<FDecoratedDragDropOp>(Operation);
		const bool bTakes = TakesAny(Watcher, Assets);
		const FText Text = bTakes
			? LOCTEXT("AddToCanvas", "Add to Unreal Canvas")
			: LOCTEXT("CanvasTakesNone", "Unreal Canvas can't take these assets");
		if (GLabelled.Pin() == Decorated && Decorated->CurrentHoverText.IdenticalTo(GLabel) && GLabel.EqualTo(Text))
		{
			return;
		}
		Decorated->SetToolTip(Text, FAppStyle::GetBrush(bTakes ? FName("Graph.ConnectorFeedback.OK") : FName("Graph.ConnectorFeedback.Error")));
		GLabelled = Decorated;
		// The text the drag now holds, so a later check can tell it from one an editor widget sets.
		GLabel = Decorated->CurrentHoverText;
	}

	FString AnswerJson(const FWatcher& Watcher, uint64 After)
	{
		TArray<TSharedPtr<FJsonValue>> Drops;
		uint64 Seq = After;
		for (const FDrop& Drop : Watcher.Drops)
		{
			TArray<TSharedPtr<FJsonValue>> Assets;
			for (const FAssetData& Asset : Drop.Assets)
			{
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("objectPath"), Asset.GetSoftObjectPath().ToString());
				Entry->SetStringField(TEXT("classPath"), Asset.AssetClassPath.ToString());
				Entry->SetStringField(TEXT("name"), Asset.AssetName.ToString());
				Assets.Add(MakeShared<FJsonValueObject>(Entry));
			}
			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetNumberField(TEXT("x"), Drop.Point.X);
			Entry->SetNumberField(TEXT("y"), Drop.Point.Y);
			Entry->SetArrayField(TEXT("assets"), Assets);
			Drops.Add(MakeShared<FJsonValueObject>(Entry));
			Seq = FMath::Max(Seq, Drop.Seq);
		}
		const TSharedRef<FJsonObject> Answer = MakeShared<FJsonObject>();
		Answer->SetNumberField(TEXT("seq"), static_cast<double>(Seq));
		Answer->SetArrayField(TEXT("drops"), Drops);
		FString Out;
		FJsonSerializer::Serialize(Answer, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
		return Out;
	}

	/** Answers the watcher's held call with the drops it has not read. */
	void Answer(FWatcher& Watcher)
	{
		if (!Watcher.Held.IsSet())
		{
			return;
		}
		const FString Text = AnswerJson(Watcher, Watcher.Held->After);
		const IModelContextProtocolTool::FResultCallback OnComplete = MoveTemp(Watcher.Held->OnComplete);
		Watcher.Held.Reset();
		// The page asks again at once: until then it still watches.
		Watcher.LastAsked = FPlatformTime::Seconds();
		OnComplete(UE::ModelContextProtocol::MakeTextResult(Text));
	}

	/** Lets go of the watcher's held call without drops. The server reserves a call's id until its callback runs, even a
	 *  call it cancelled. */
	void Release(FWatcher& Watcher)
	{
		if (!Watcher.Held.IsSet())
		{
			return;
		}
		const IModelContextProtocolTool::FResultCallback OnComplete = MoveTemp(Watcher.Held->OnComplete);
		Watcher.Held.Reset();
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No longer watching for drags.")));
	}

	/** The watcher of ProcessId while it watches: a call held, or one answered a moment ago. A page that stopped asking
	 *  (it moved to another editor, or went away) has its drags neither labelled nor taken. */
	FWatcher* WatcherOf(uint32 ProcessId)
	{
		FWatcher* Watcher = GWatchers.Find(ProcessId);
		const bool bWatching = Watcher != nullptr
			&& (Watcher->Held.IsSet() || FPlatformTime::Seconds() - Watcher->LastAsked < BetweenCallsSeconds);
		return bWatching ? Watcher : nullptr;
	}

	void Released(const FVector2D& Point)
	{
		TArray<FAssetData> Assets = DraggedAssets();
		if (Assets.IsEmpty())
		{
			return;
		}
		FWatcher* Watcher = WatcherOf(ProcessAt(Point));
		if (Watcher == nullptr)
		{
			return;
		}
		Unlabel();
		// Counted from the clock, so a page that read a drop of this editor before it restarted reads the next one too.
		GLastSeq = FMath::Max(GLastSeq + 1, static_cast<uint64>((FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalMilliseconds()));
		FDrop& Drop = Watcher->Drops.AddDefaulted_GetRef();
		Drop.Seq = GLastSeq;
		Drop.At = FPlatformTime::Seconds();
		Drop.Point = Point;
		Drop.Assets = MoveTemp(Assets);
		UE_LOGF(LogUnrealCanvasBridge, Log, "WatchAssetDrags: %d asset(s) let go over Unreal Canvas App at (%.0f, %.0f)",
			Drop.Assets.Num(), Point.X, Point.Y);
		// Ended here, before Slate takes the button up: over another program's window Slate looks for the point in this
		// editor's windows by their rectangles alone, so a viewport or folder the App covers would take the drop too.
		FSlateApplication::Get().CancelDragDrop();
		// The App, now in front, asks this editor to write the assets out next; the background would slow each answer.
		BackgroundThrottle::KeepFullRateFor(ExportFullRateSeconds);
		Answer(*Watcher);
		BringToFront(Point);
	}

	/** Sees the button go up before Slate does: Slate knows nothing of the other program's window it was let go over. */
	class FReleaseWatch : public IInputProcessor
	{
	public:
		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				Released(FVector2D(MouseEvent.GetScreenSpacePosition()));
			}
			return false;
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("UnrealCanvasAssetDragWatch");
		}
	};

	void Stop()
	{
		Unlabel();
		if (GReleaseWatch.IsValid())
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().UnregisterInputPreProcessor(GReleaseWatch);
			}
			GReleaseWatch.Reset();
		}
		if (GTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(GTicker);
			GTicker.Reset();
		}
	}

	bool Tick(float /*DeltaTime*/)
	{
		const double Now = FPlatformTime::Seconds();
		// Collected first: a held call's answer can reach the server, which may call in again.
		TArray<uint32> HeldTooLong;
		for (TMap<uint32, FWatcher>::TIterator It = GWatchers.CreateIterator(); It; ++It)
		{
			FWatcher& Watcher = It.Value();
			Watcher.Drops.RemoveAll([Now](const FDrop& Drop)
			{
				return Now - Drop.At > DropKeepSeconds;
			});
			if (Watcher.Held.IsSet() && Now - Watcher.Held->Since >= HoldSeconds)
			{
				HeldTooLong.Add(It.Key());
			}
			// Kept while it holds a drop: a page whose answer was lost asks again for it.
			else if (!Watcher.Held.IsSet() && Watcher.Drops.IsEmpty() && Now - Watcher.LastAsked >= ForgetSeconds)
			{
				It.RemoveCurrent();
			}
		}
		for (const uint32 ProcessId : HeldTooLong)
		{
			if (FWatcher* Watcher = GWatchers.Find(ProcessId))
			{
				Answer(*Watcher);
			}
		}

		if (GWatchers.IsEmpty() || !FSlateApplication::IsInitialized())
		{
			// Returning false removes this ticker.
			GTicker.Reset();
			Stop();
			return false;
		}
		const TArray<FAssetData> Assets = DraggedAssets();
		const FWatcher* Watcher = Assets.IsEmpty() ? nullptr : WatcherOf(ProcessAt(FVector2D(FSlateApplication::Get().GetCursorPos())));
		if (Watcher != nullptr)
		{
			Label(*Watcher, Assets);
		}
		else
		{
			Unlabel();
		}
		return true;
	}

	void Start()
	{
		if (!GTicker.IsValid())
		{
			GTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
		}
		if (!GReleaseWatch.IsValid())
		{
			GReleaseWatch = MakeShared<FReleaseWatch>();
			FSlateApplication::Get().RegisterInputPreProcessor(GReleaseWatch);
		}
	}

	void Watch(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const IModelContextProtocolTool::FResultCallback& OnComplete)
	{
		double ProcessIdNumber = 0.0;
		if (!Params.IsValid() || !Params->TryGetNumberField(TEXT("pid"), ProcessIdNumber) || ProcessIdNumber < 1.0
			|| ProcessIdNumber > static_cast<double>(MAX_uint32) || FMath::FloorToDouble(ProcessIdNumber) != ProcessIdNumber
			|| static_cast<uint32>(ProcessIdNumber) == FPlatformProcess::GetCurrentProcessId())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Name the program to watch for: pid, the process id of another program on this computer.")));
			return;
		}
		if (!FSlateApplication::IsInitialized() || bGShutDown)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("This editor has no user interface to drag from.")));
			return;
		}
		// Seqs are milliseconds of this computer's clock, so a page that starts asks with the current time (or -1) and
		// takes no drop of the page before it.
		double AfterNumber = 0.0;
		Params->TryGetNumberField(TEXT("after"), AfterNumber);
		// Seqs are milliseconds of the clock, far inside the range a double holds exactly: one past it is clamped there,
		// not converted out of range.
		constexpr double MaxSeq = 9007199254740992.0;
		const uint64 After = AfterNumber < 0.0 ? GLastSeq : static_cast<uint64>(FMath::Min(AfterNumber, MaxSeq));

		const double Now = FPlatformTime::Seconds();
		FWatcher& Watcher = GWatchers.FindOrAdd(static_cast<uint32>(ProcessIdNumber));
		Watcher.Classes.Reset();
		Params->TryGetStringArrayField(TEXT("classes"), Watcher.Classes);
		Watcher.LastAsked = Now;
		Watcher.Drops.RemoveAll([After, Now](const FDrop& Drop)
		{
			return Drop.Seq <= After || Now - Drop.At > DropKeepSeconds;
		});
		// A process has one call held: a new one means the page stopped waiting on the old.
		Release(Watcher);
		Watcher.Held = FHeldCall{ RequestId, OnComplete, Now, After };
		if (!Watcher.Drops.IsEmpty())
		{
			Answer(Watcher);
		}
		Start();
	}

	void Cancel(const FModelContextProtocolToolRequestId& RequestId)
	{
		for (TPair<uint32, FWatcher>& Entry : GWatchers)
		{
			if (Entry.Value.Held.IsSet() && Entry.Value.Held->RequestId == RequestId)
			{
				// The page stopped waiting (it moved to another editor, or went away): it no longer watches.
				Entry.Value.LastAsked = 0.0;
				Release(Entry.Value);
				return;
			}
		}
	}
}

namespace UE::UnrealCanvasBridge
{
	void AddAssetDragWatchTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Add(MakeShared<FUnrealCanvasWatchAssetDragsTool>());
	}

	void ShutdownAssetDragWatch()
	{
		AssetDragWatch::bGShutDown = true;
		AssetDragWatch::Stop();
		// Each held call is let go while the MCP server is still up; their callbacks are the server's.
		for (TPair<uint32, AssetDragWatch::FWatcher>& Entry : AssetDragWatch::GWatchers)
		{
			AssetDragWatch::Release(Entry.Value);
		}
		AssetDragWatch::GWatchers.Empty();
	}
}

FString FUnrealCanvasWatchAssetDragsTool::GetDescription() const
{
	return TEXT(
		"Waits for the user to drag assets from this editor onto Unreal Canvas App on this computer, which a drag in this "
		"editor cannot drop on by itself. pid is the App's process id; classes are the asset class paths it takes, so "
		"the drag's label over the App says whether it takes them; after is the seq of the last answer read, and at "
		"first the current time in milliseconds since 1970 (seqs count from that clock) or -1, for drops from then on. "
		"Answers {seq, drops: [{x, y, assets: [{objectPath, classPath, name}]}]} when assets are let go over a window of "
		"that process (x, y in desktop pixels), or with no drops after 20 seconds. Call again with after = seq.");
}

TSharedPtr<FJsonObject> FUnrealCanvasWatchAssetDragsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Number;
	Number.Set(TEXT("type"), TEXT("number"));

	FJsonDomBuilder::FObject ClassItem;
	ClassItem.Set(TEXT("type"), TEXT("string"));
	FJsonDomBuilder::FObject Classes;
	Classes.Set(TEXT("type"), TEXT("array"));
	Classes.Set(TEXT("items"), ClassItem);

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("pid"), Number);
	Properties.Set(TEXT("classes"), Classes);
	Properties.Set(TEXT("after"), Number);

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), FJsonDomBuilder::FArray().Add(TEXT("pid")));
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasWatchAssetDragsTool::RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	// On the next tick, outside the server's handling of the request: answering can then never re-enter it.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([RequestId, Params, OnComplete](float) -> bool
	{
		UE::UnrealCanvasBridge::AssetDragWatch::Watch(RequestId, Params, OnComplete);
		return false;
	}));
}

void FUnrealCanvasWatchAssetDragsTool::CancelAsync(const FModelContextProtocolToolRequestId& RequestId)
{
	// After the RunAsync it cancels: the core ticker runs its tickers in the order they were added.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([RequestId](float) -> bool
	{
		UE::UnrealCanvasBridge::AssetDragWatch::Cancel(RequestId);
		return false;
	}));
}

#undef LOCTEXT_NAMESPACE
