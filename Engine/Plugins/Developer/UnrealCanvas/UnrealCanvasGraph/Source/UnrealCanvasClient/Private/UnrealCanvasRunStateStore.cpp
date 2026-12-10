// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunStateStore.h"

#include "HAL/IConsoleManager.h"
#include "UnrealCanvasClientModule.h"

FUnrealCanvasRunStateStore& FUnrealCanvasRunStateStore::Get()
{
	static FUnrealCanvasRunStateStore Store;
	return Store;
}

void FUnrealCanvasRunStateStore::ReleasePath(const FUnrealCanvasRunKey& Key)
{
	TArray<FString> Path;
	if (!PathsByKey.RemoveAndCopyValue(Key, Path))
	{
		return;
	}
	for (const FString& CanvasId : Path)
	{
		if (int32* Count = RunningByCanvas.Find(CanvasId))
		{
			if (--(*Count) <= 0)
			{
				RunningByCanvas.Remove(CanvasId);
			}
		}
	}
}

void FUnrealCanvasRunStateStore::Set(const FUnrealCanvasRunKey& Key, const FUnrealCanvasNodeRunState& State, const TArray<FString>& CanvasPath)
{
	if (Key.CanvasId.IsEmpty() || Key.NodeId.IsEmpty())
	{
		return;
	}

	// Whatever this key was contributing stops contributing now, whether it is being replaced or
	// removed. Doing it up front means the running/not-running transitions need no special cases.
	ReleasePath(Key);

	if (State.IsIdle())
	{
		States.Remove(Key);
		ChangedEvent.Broadcast();
		return;
	}

	States.Add(Key, State);

	if (State.IsRunning())
	{
		// De-duplicated: a caller that repeats the canvas (or hands over a path already ending in it)
		// must not count it twice, because a double count releases to one and leaves a container lit.
		TArray<FString> Path = CanvasPath;
		Path.AddUnique(Key.CanvasId);
		for (const FString& CanvasId : Path)
		{
			if (!CanvasId.IsEmpty())
			{
				RunningByCanvas.FindOrAdd(CanvasId, 0)++;
			}
		}
		PathsByKey.Add(Key, MoveTemp(Path));
	}

	ChangedEvent.Broadcast();
}

void FUnrealCanvasRunStateStore::Clear(const FUnrealCanvasRunKey& Key)
{
	ReleasePath(Key);
	if (States.Remove(Key) > 0)
	{
		ChangedEvent.Broadcast();
	}
}

void FUnrealCanvasRunStateStore::ClearAll()
{
	if (States.Num() == 0 && RunningByCanvas.Num() == 0)
	{
		return;
	}
	States.Empty();
	PathsByKey.Empty();
	RunningByCanvas.Empty();
	ChangedEvent.Broadcast();
}

const FUnrealCanvasNodeRunState* FUnrealCanvasRunStateStore::Find(const FUnrealCanvasRunKey& Key) const
{
	return States.Find(Key);
}

bool FUnrealCanvasRunStateStore::IsCanvasRunning(const FString& CanvasId) const
{
	const int32* Count = RunningByCanvas.Find(CanvasId);
	return Count && *Count > 0;
}

double FUnrealCanvasRunStateStore::GetCanvasRunStartedAtMs(const FString& CanvasId) const
{
	if (!IsCanvasRunning(CanvasId))
	{
		return 0.0;
	}

	// A linear walk over live runs, not over the canvas: there are as many entries here as there are
	// generations in flight, which is single digits.
	double Earliest = 0.0;
	for (const TPair<FUnrealCanvasRunKey, TArray<FString>>& Entry : PathsByKey)
	{
		if (!Entry.Value.Contains(CanvasId))
		{
			continue;
		}
		const FUnrealCanvasNodeRunState* State = States.Find(Entry.Key);
		if (!State || State->RunStartedAtMs <= 0.0)
		{
			continue;
		}
		Earliest = Earliest > 0.0 ? FMath::Min(Earliest, State->RunStartedAtMs) : State->RunStartedAtMs;
	}
	return Earliest;
}

void FUnrealCanvasRunStateStore::SetVisibleCanvasPath(const TArray<FString>& Path)
{
	VisibleCanvasPath = Path;
}

namespace
{
	/**
	 * UnrealCanvas.SimulateNodeState -- drive a node's run affordances with no provider and no network.
	 *
	 * This exists because the document corpus cannot exercise them at all: all 2897 nodes across 332
	 * canvases are `idle`, and no canvas anyone can open will ever draw a spinner, a percentage or a
	 * progress bar. Waiting for a real generation to test the chips means a slow, non-deterministic,
	 * network-dependent loop that cannot produce the interesting states on demand (indeterminate, 0%,
	 * 99.9%, a failure) -- so the simulation is not a shortcut around the real path, it is the only
	 * way to assert these surfaces at all until FUnrealCanvasRunCoordinator lands, and it stays useful after,
	 * because it can hold a state still while a harness looks at it.
	 *
	 * It writes the same store the coordinator will write, so what it exercises is the shipping
	 * renderer rather than a test double.
	 */
	void SimulateNodeState(const TArray<FString>& Args)
	{
		if (Args.Num() < 3)
		{
			UE_LOGF(LogUnrealCanvasClient, Display,
				"Usage: UnrealCanvas.SimulateNodeState <canvasId|.> <nodeId> <idle|running|streaming|done|error> "
				"[progress 0..1 | -] [message...]\n"
				"  '.' is the canvas on screen (deepest level of the breadcrumb).\n"
				"  'idle' clears the live state, handing the node back to what its document records.\n"
				"  '-' for progress means indeterminate: a shimmer instead of a filling bar.\n"
				"  With 'error', the message is the failure text; otherwise it is the status chip.");
			return;
		}

		FUnrealCanvasRunStateStore& Store = FUnrealCanvasRunStateStore::Get();

		TArray<FString> Path;
		FString CanvasId = Args[0];
		if (CanvasId == TEXT("."))
		{
			Path = Store.GetVisibleCanvasPath();
			if (Path.Num() == 0)
			{
				UE_LOGF(LogUnrealCanvasClient, Warning, "UnrealCanvas.SimulateNodeState: no canvas is open, so '.' names nothing.");
				return;
			}
			CanvasId = Path.Last();
		}

		const FUnrealCanvasRunKey Key{ CanvasId, Args[1] };

		FUnrealCanvasNodeRunState State;
		State.RawStatus = Args[2].ToLower();
		State.Status = FUnrealCanvasNodeRunState::ParseStatus(State.RawStatus);

		// An unknown word would silently park the node as idle, which looks exactly like the command
		// having done nothing. Say so instead.
		if (State.Status == EUnrealCanvasNodeStatus::Idle && !State.RawStatus.Equals(TEXT("idle")))
		{
			UE_LOGF(LogUnrealCanvasClient, Warning,
				"UnrealCanvas.SimulateNodeState: '%ls' is not a status. Use idle|running|streaming|done|error.",
				*Args[2]);
			return;
		}

		if (Args.Num() > 3 && Args[3] != TEXT("-"))
		{
			State.Progress = FCString::Atof(*Args[3]);
		}

		if (Args.Num() > 4)
		{
			const FString Message = FString::Join(TArray<FString>(Args.GetData() + 4, Args.Num() - 4), TEXT(" "));
			if (State.IsError())
			{
				State.ErrorMessage = Message;
			}
			else
			{
				State.StatusMessage = Message;
			}
		}

		if (State.IsRunning())
		{
			// Keep the original start across updates: a harness stepping a node from 10% to 90% is
			// describing ONE run, and re-stamping the clock would reset the elapsed timer each step --
			// which would also hide the bug where the timer is re-stamped by the real coordinator.
			const FUnrealCanvasNodeRunState* Previous = Store.Find(Key);
			State.RunStartedAtMs = Previous && Previous->IsRunning() && Previous->RunStartedAtMs > 0.0
				? Previous->RunStartedAtMs
				: FUnrealCanvasNodeRunState::NowMs();
		}
		else if (const FUnrealCanvasNodeRunState* Previous = Store.Find(Key);
			Previous && Previous->IsRunning() && Previous->RunStartedAtMs > 0.0)
		{
			// Finishing a simulated run leaves behind the duration the real one would have, so the
			// "timer clears on completion, duration survives elsewhere" rule is testable.
			State.RunDurationMs = FUnrealCanvasNodeRunState::NowMs() - Previous->RunStartedAtMs;
		}

		Store.Set(Key, State, Path);

		UE_LOGF(LogUnrealCanvasClient, Display, "UnrealCanvas.SimulateNodeState: %ls/%ls -> %ls%ls%ls (%d live)",
			*Key.CanvasId, *Key.NodeId, *State.StatusText(),
			State.Progress.IsSet() ? *FString::Printf(TEXT(" %.0f%%"), State.Progress.GetValue() * 100.f) : TEXT(""),
			State.StatusMessage.IsEmpty() && State.ErrorMessage.IsEmpty()
				? TEXT("")
				: *FString::Printf(TEXT(" \"%s\""), State.ErrorMessage.IsEmpty() ? *State.StatusMessage : *State.ErrorMessage),
			Store.Num());
	}

	FAutoConsoleCommand CmdSimulateNodeState(
		TEXT("UnrealCanvas.SimulateNodeState"),
		TEXT("Drive one node's live run state: UnrealCanvas.SimulateNodeState <canvasId|.> <nodeId> "
			 "<idle|running|streaming|done|error> [progress 0..1 | -] [message...]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SimulateNodeState));

	FAutoConsoleCommand CmdClearNodeStates(
		TEXT("UnrealCanvas.ClearNodeStates"),
		TEXT("Forget every live node run state, handing every node back to what its document records."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			const int32 Was = FUnrealCanvasRunStateStore::Get().Num();
			FUnrealCanvasRunStateStore::Get().ClearAll();
			UE_LOGF(LogUnrealCanvasClient, Display, "UnrealCanvas.ClearNodeStates: cleared %d live state(s).", Was);
		}));

	FAutoConsoleCommand CmdNodeStates(
		TEXT("UnrealCanvas.NodeStates"),
		TEXT("List every live node run state, and which canvases count as running because of them."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			const FUnrealCanvasRunStateStore& Store = FUnrealCanvasRunStateStore::Get();
			UE_LOGF(LogUnrealCanvasClient, Display, "Unreal Canvas live run states: %d", Store.Num());
			const double Now = FUnrealCanvasNodeRunState::NowMs();
			for (const TPair<FUnrealCanvasRunKey, FUnrealCanvasNodeRunState>& Entry : Store.GetAll())
			{
				UE_LOGF(LogUnrealCanvasClient, Display, "  %ls/%ls  %ls  %ls  %ls  %ls",
					*Entry.Key.CanvasId, *Entry.Key.NodeId, *Entry.Value.StatusText(),
					Entry.Value.ProgressText().IsEmpty() ? TEXT("--") : *Entry.Value.ProgressText(),
					Entry.Value.ElapsedText(Now).IsEmpty() ? TEXT("--") : *Entry.Value.ElapsedText(Now),
					Entry.Value.ErrorMessage.IsEmpty() ? *Entry.Value.StatusMessage : *Entry.Value.ErrorMessage);
			}
			const TArray<FString>& Visible = Store.GetVisibleCanvasPath();
			UE_LOGF(LogUnrealCanvasClient, Display, "  visible canvas path: %ls",
				Visible.Num() > 0 ? *FString::Join(Visible, TEXT(" > ")) : TEXT("(nothing open)"));
			for (const FString& CanvasId : Visible)
			{
				UE_LOGF(LogUnrealCanvasClient, Display, "    %ls running: %ls",
					*CanvasId, Store.IsCanvasRunning(CanvasId) ? TEXT("yes") : TEXT("no"));
			}
		}));
}
