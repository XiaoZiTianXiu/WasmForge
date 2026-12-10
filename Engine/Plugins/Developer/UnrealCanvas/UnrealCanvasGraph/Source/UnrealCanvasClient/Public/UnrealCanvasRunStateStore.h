// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeRunState.h"

/** Which node, on which canvas. Canvas-qualified because node ids are only unique within a canvas,
 *  and a run inside a subgraph is a run on a different canvas than the one on screen. */
struct FUnrealCanvasRunKey
{
	FString CanvasId;
	FString NodeId;

	bool operator==(const FUnrealCanvasRunKey& Other) const
	{
		return CanvasId == Other.CanvasId && NodeId == Other.NodeId;
	}

	friend uint32 GetTypeHash(const FUnrealCanvasRunKey& Key)
	{
		return HashCombine(GetTypeHash(Key.CanvasId), GetTypeHash(Key.NodeId));
	}
};

/**
 * What is running RIGHT NOW, as opposed to what the document last recorded.
 *
 * The document is the wrong place for a live run: it is written on save, it is shared with the web
 * UI, and a canvas the user is only looking at should not be dirtied by a generation ticking a
 * percentage. So a run writes here, the document keeps history, and every reader asks for the live
 * state first and falls back to the document -- one expression (`live ? live : document`), which is
 * what keeps the simulated path and the real coordinator rendering through the same code.
 *
 * **Ancestor propagation is the reason `Set` takes a path.** A container node's body has to show
 * that its subgraph is working, and the web gets that by walking the child canvas in its store
 * (`childIsRunning`). Slate loads child documents lazily, so walking them would mean fetching every
 * child canvas of every container just to answer "is anything happening in there" -- a fetch storm
 * for a chip. Instead the writer, which always knows which canvases it descended through, hands over
 * that path, and each canvas on it counts one more running node. `IsCanvasRunning` is then a single
 * map lookup at any depth, with no documents loaded.
 *
 * Process-wide and transient by design: it is the *current* run, it never persists, and there is one
 * editor. The run code (FUnrealCanvasRunCoordinator and the run chains) writes it in production; the
 * `UnrealCanvas.SimulateNodeState` console command also writes it, so the running/progress/error surfaces can
 * be driven and asserted with no provider, no network and no waiting.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasRunStateStore
{
public:
	static FUnrealCanvasRunStateStore& Get();

	/**
	 * Record (or replace) a node's live state.
	 *
	 * `CanvasPath` is root-first and must end with the key's own canvas; pass it whenever the node is
	 * inside a nested canvas, or no container above it will light up. An empty path is treated as the
	 * key's canvas alone, which is the right answer for a run started on the canvas on screen.
	 *
	 * An idle state with nothing to say is stored as a removal: keeping an entry that says "not
	 * running, no error" would shadow the document's own record of the last run for no gain.
	 */
	void Set(const FUnrealCanvasRunKey& Key, const FUnrealCanvasNodeRunState& State, const TArray<FString>& CanvasPath = TArray<FString>());

	/** Forget one node's live state, falling back to whatever the document says. */
	void Clear(const FUnrealCanvasRunKey& Key);

	/** Forget everything. What a cancelled-everything or a closed project does. */
	void ClearAll();

	/** The live state for a node, or null when the document is the only source. */
	const FUnrealCanvasNodeRunState* Find(const FUnrealCanvasRunKey& Key) const;

	/** True when any node on this canvas -- or on any canvas nested below it, via the paths writers
	 *  hand to Set -- is running. This is the container node's question. */
	bool IsCanvasRunning(const FString& CanvasId) const;

	/** The earliest start time among running nodes on (or under) this canvas, or 0 when none is known.
	 *  A container's timer counts from when its subgraph started working, which is the first of them --
	 *  the web takes the first running node it finds, which for a single-run subgraph is the same node. */
	double GetCanvasRunStartedAtMs(const FString& CanvasId) const;

	/** How many nodes are live-tracked. For the debug dump and for tests. */
	int32 Num() const { return States.Num(); }

	/** Every live entry, for the debug dump. Ordering is the map's, i.e. unspecified. */
	const TMap<FUnrealCanvasRunKey, FUnrealCanvasNodeRunState>& GetAll() const { return States; }

	/**
	 * The canvas stack on screen, root first.
	 *
	 * Set by the graph view whenever it shows a canvas. Two uses, both about not making a caller
	 * re-derive something the editor already knows: `UnrealCanvas.SimulateNodeState .` names the canvas the
	 * user is looking at, and a run started from the UI gets its ancestor path for free.
	 */
	void SetVisibleCanvasPath(const TArray<FString>& Path);
	const TArray<FString>& GetVisibleCanvasPath() const { return VisibleCanvasPath; }

	/** Fired after any change, so widgets refresh without polling the store. */
	FSimpleMulticastDelegate& OnChanged() { return ChangedEvent; }

private:
	/** Drop a key's contribution to RunningByCanvas. Called before every overwrite and every removal;
	 *  counting is what makes IsCanvasRunning O(1), and an un-decremented count is a spinner that
	 *  never stops. */
	void ReleasePath(const FUnrealCanvasRunKey& Key);

	TMap<FUnrealCanvasRunKey, FUnrealCanvasNodeRunState> States;

	/** The path each running key contributed to, so it can be released exactly once. Only running keys
	 *  appear here -- an errored or done entry contributes nothing to a container's chip. */
	TMap<FUnrealCanvasRunKey, TArray<FString>> PathsByKey;

	/** Canvas id -> number of running nodes on it or under it. */
	TMap<FString, int32> RunningByCanvas;

	TArray<FString> VisibleCanvasPath;

	FSimpleMulticastDelegate ChangedEvent;
};
