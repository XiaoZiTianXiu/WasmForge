// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * What a node is doing right now.
 *
 * Mirrors the web's `NodeStatus` union (`src/types/graph.ts`) exactly, including the fact that TWO
 * of the five values mean "working": a one-shot generation is `running` and a realtime node feeding
 * frames is `streaming`. Everything that asks "is this node busy" has to accept both, which is why
 * `IsRunning()` exists rather than callers comparing to a single value -- the web learned the same
 * lesson and wrote `isNodeRunning` for it ("raw status comparisons drift when a third active state
 * is added").
 */
enum class EUnrealCanvasNodeStatus : uint8
{
	Idle,
	Running,
	Streaming,
	Done,
	Error,
};

/**
 * A node's run state: busy or not, how far along, what it said, and what went wrong.
 *
 * Headless and document-first. The canvas JSON records these fields, so a node that was mid-run
 * when the editor closed, or that failed a week ago, reads back with no server and no coordinator
 * -- and the same struct is what a live run writes (see FUnrealCanvasRunStateStore), so the widget has
 * one shape to render rather than two code paths that drift.
 *
 * **Running-first gating is load-bearing, not stylistic.** Over the 332-canvas reference corpus
 * every one of 2897 nodes is `idle`, and yet three of them still carry a `progress` (0.89, 0.8, 0)
 * and two a `statusMessage` ("Generating…") left behind by a run that ended without clearing them.
 * A renderer that showed a percentage whenever `progress` was present would put "89%" on an idle
 * node forever. So every derived readout here answers empty unless the node is actually running,
 * matching what the web draws (`effectiveRunning && typeof node.progress === "number"`).
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasNodeRunState
{
	EUnrealCanvasNodeStatus Status = EUnrealCanvasNodeStatus::Idle;

	/**
	 * `status` exactly as the document spells it, or empty when it omits the field.
	 *
	 * Kept beside the parsed enum because an unrecognised status parses to Idle -- the safe render --
	 * and a state channel that reported only "idle" for it would hide the one fact worth knowing:
	 * that this build and that document disagree about the vocabulary.
	 */
	FString RawStatus;

	FString ErrorMessage;

	/** Wall-clock milliseconds since the Unix epoch, as JS `Date.now()` writes it. 0 = unknown, which
	 *  is a real case: a running node saved by an older build has no start time. */
	double RunStartedAtMs = 0.0;

	/** How long the last completed run took, in milliseconds. Deliberately not shown on the node --
	 *  the web moved it to the info popout because a timer that keeps a finished number on
	 *  screen reads as "still going". Carried so that panel has it. */
	double RunDurationMs = 0.0;

	/** 0..1 when the provider reports progress; unset means indeterminate, which is the common case.
	 *  Unset and 0 are genuinely different: one draws a shimmer, the other an empty determinate bar. */
	TOptional<float> Progress;

	/** The provider's own word for the current phase -- "queued", "in-progress", "finalizing". */
	FString StatusMessage;

	/** Busy: a one-shot run or a live stream. The only test any caller should make. */
	bool IsRunning() const { return Status == EUnrealCanvasNodeStatus::Running || Status == EUnrealCanvasNodeStatus::Streaming; }

	bool IsError() const { return Status == EUnrealCanvasNodeStatus::Error; }

	/** True when nothing here is worth showing -- idle, no error, nothing in flight. */
	bool IsIdle() const { return Status == EUnrealCanvasNodeStatus::Idle && ErrorMessage.IsEmpty(); }

	/** Read the run fields out of one entry of the document's `nodes` array. Never fails: a node with
	 *  none of these fields is idle, which is what 2897 of 2897 corpus nodes are. */
	static FUnrealCanvasNodeRunState FromNodeJson(const TSharedPtr<FJsonObject>& NodeJson);

	/** The web's five status strings. Anything else -- including empty -- is Idle, because a status
	 *  this build does not know is not a reason to draw a spinner that never stops. */
	static EUnrealCanvasNodeStatus ParseStatus(const FString& Status);

	/** The canonical string for a status, i.e. what the web would have written. */
	static const TCHAR* StatusToString(EUnrealCanvasNodeStatus InStatus);

	/** What to report this status as: the document's own spelling when it had one, else the canonical
	 *  string. So a harness sees `"idle"` for an omitted field and the raw oddity for a strange one. */
	FString StatusText() const { return RawStatus.IsEmpty() ? StatusToString(Status) : RawStatus; }

	/** `m:ss`, the web's own format (`fmtTimer`): whole seconds, minutes uncapped, seconds zero-padded. */
	static FString FormatElapsed(double ElapsedMs);

	/**
	 * The live timer, or empty.
	 *
	 * LIVE-ONLY, deliberately: empty the moment the node stops, and empty for a running
	 * node whose start time is unknown rather than showing a wrong "0:00" counted from now.
	 */
	FString ElapsedText(double NowMs) const;

	/** "42%", or empty when not running or not determinate. Rounded, not truncated, so 0.999 reads as
	 *  100% rather than 99% -- the same reason the web uses Math.round here. */
	FString ProgressText() const;

	/** Wall clock in the same units as RunStartedAtMs, so an elapsed time is a subtraction. */
	static double NowMs();
};
