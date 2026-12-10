// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class SGraphEditor;
class SWidget;

/**
 * What the Unreal Canvas editor currently believes is on screen, written out as JSONL for a harness to read.
 *
 * This exists because driving a Slate UI from outside gives you Slate's answers, not Unreal Canvas's. The
 * document store mirrors widgets and the inspector clicks them, and between them they can say
 * "a widget tagged UnrealCanvas.Details.NodeTitle reads 'TF0020'" -- but they cannot say which canvas is
 * open, at what depth, at what zoom, which of 37 nodes are actually inside the viewport, or which one
 * the graph thinks is selected. Every one of those has to be inferred from what happens to be
 * readable, and an inference is exactly what fails silently.
 *
 * The specific cost that justified building it: a whole investigation went into an "empty" details
 * panel that was in fact correct and fully populated, and into node clicks the toolset "refused" --
 * both because the editor window was 1280x720, so the widgets were never arranged, never painted, and
 * therefore invisible to the mirror and unhittable by the inspector. A per-node "is this inside the
 * viewport" flag would have answered it in one read. So that flag is here, and so is the geometry it
 * is derived from, because the next such question will be a different one.
 *
 * Why a file and not a new MCP toolset: a toolset would make the shipping UnrealCanvasGraph plugin depend
 * on the experimental ToolsetRegistry plugin, which is not a trade worth making for test tooling. A
 * JSONL sink needs nothing that is not already linked, works in a cooked or headless editor, and --
 * because it appends rather than replaces -- yields a TIME SERIES. That matters more than it sounds:
 * the run slice's assertions are about transitions (queued -> running, progress 0 -> 100, a version
 * appearing), and a snapshot endpoint polled by a harness sees only whatever it managed to catch.
 *
 * Off unless asked for: `-UnrealCanvasDebugState` on the command line, or `UnrealCanvas.DebugState 1`.
 */
namespace UnrealCanvasDebugState
{
	/** True when the sink is on. Cheap enough to call before building a payload, and callers should:
	 *  building a 37-node snapshot for a file nobody is writing is pure waste. */
	bool IsEnabled();

	/** `<ProjectSaved>/UnrealCanvas/state.jsonl`. Emitted into the log once per session so a harness that
	 *  cannot guess the project's Saved dir can find it by reading the log it already reads. */
	FString FilePath();

	/**
	 * Append one line: `{"channel":..., "event":..., "seq":n, "t":<utc iso8601>, ...State}`.
	 *
	 * The wrapper fields are added here rather than by the caller so every line is comparable, and so
	 * that State stays free of anything that changes on its own -- which is what makes EmitIfChanged
	 * possible below.
	 *
	 * `Channel` is on the LINE, not just in the dedupe key, and that is load-bearing the moment a
	 * second surface publishes. Every reader of this file takes the tail as "the current state"; with
	 * two writers interleaved, the tail is whichever surface moved last, so a reader waiting on the
	 * graph's fields gets a details payload that will never satisfy it and times out blaming the graph.
	 * Naming the channel per line lets a reader say which surface it is asking about.
	 */
	void Emit(const FString& Channel, const FString& Event, const TSharedRef<FJsonObject>& State);

	/**
	 * Append only when State differs from the last payload emitted on this Channel.
	 *
	 * This is what lets the sink be driven by a timer without becoming a firehose. Geometry changes --
	 * a resize, a pan, a zoom, a splitter drag -- fire no event anybody can hook, so the only honest
	 * way to keep the tail current is to look periodically; and the only way to look periodically
	 * without writing 120 identical lines a minute is to compare. Returns true when it wrote.
	 */
	bool EmitIfChanged(const FString& Channel, const FString& Event, const TSharedRef<FJsonObject>& State);

	/**
	 * The graph panel as it is actually laid out: zoom, view offset, panel rect, selection, and one
	 * entry per node with its document rect, its on-screen rect, and whether the panel considers it
	 * inside the viewport.
	 *
	 * `inView` comes from the panel's OWN culling list rather than from arithmetic on the view
	 * transform. That is deliberate: a node the panel has culled is a node the inspector cannot click
	 * and the mirror does not hold, so the harness needs the panel's answer, not a second opinion that
	 * agrees with it most of the time.
	 */
	TSharedRef<FJsonObject> DescribeGraph(const TSharedPtr<SGraphEditor>& GraphEditor);

	/** The window a widget lives in, plus the widget's own rect within it. Screen units, which is what
	 *  `Windows("list")` and the inspector's own geometry report, so the two can be compared directly. */
	TSharedRef<FJsonObject> DescribeSurface(const TSharedPtr<const SWidget>& Widget);

	/**
	 * The live-media pool: the cap, and one entry per heavy viewer currently holding a slot.
	 *
	 * Here because a video tile is the one part of this editor whose correctness is invisible to
	 * everything else the harness can read. A widget mirror can see that a `UnrealCanvas.VideoPreview`
	 * exists; it cannot see whether a frame ever arrived, whether the file decoded, whether playback
	 * is running or whether the tile is dark because the budget refused it a decoder -- and those
	 * four look identical from outside while meaning entirely different things. They are also the
	 * states this viewer is most likely to be wrong in.
	 *
	 * Empty pool publishes nothing, matching `runs`: a canvas with no heavy viewers should emit the
	 * same line it emitted before this existed.
	 */
	TSharedRef<FJsonObject> DescribeLiveMediaPool();

	/**
	 * The still-image decode queue: how far through the current batch, and how much of it is moving.
	 *
	 * The same argument as the live-media pool one level down. A tile with no picture in it can be
	 * waiting its turn, decoding right now, or pointing at a blob that is not on this machine -- and
	 * all three draw as an empty box, deliberately (a spinner per tile is dozens of animating widgets
	 * on a canvas open). The readout in the corner tells a user which; this tells a check.
	 *
	 * Idle publishes nothing, matching `runs` and `liveMedia`.
	 */
	TSharedRef<FJsonObject> DescribeImageLoadQueue();
}
