// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The engine side of the page contract (Docs/PageContract.md), including the boot phases.
//
// Events the page receives (window.dispatchEvent), all present in Shipping:
//   ue-first-frame   the first frame presented after the startup level loaded (old name: ue-engine-ready)
//   ue-ready         the game is ready: the cover may lift (old names: ue-site-ready, ue-interactive); the console line
//                    "UE_RUN READY" goes out at the same time, for builds whose log reaches the page
//   ue-progress      {fraction}: loading of the startup level, 0..1
// The default ready rule: web.ReadyFrames frames (default 5) presented after the startup level loaded, with no package still
// loading asynchronously and no hold. A game that has more to do before the player sees it holds the ready signal:
//   FWasmPageBridge::HoldReady(TEXT("MyIntro"));  ...  FWasmPageBridge::ReleaseReady(TEXT("MyIntro"));
// or turns the rule off (web.ReadyRule 0) and calls FWasmPageBridge::MarkReady() itself.
// The pipeline hold (web.ReadyHoldPipelines, default 0; 1 turns it on): with the ready signal the engine announces a hold ('ue-hold' {capMs},
// "UE_RUN HOLD <ms>") and the page keeps its cover up until 'ue-settled' {heldMs, reason} ("UE_RUN SETTLED <ms> settled|cap"):
// web.ReadyFrames frames in a row in which the web RHI skipped no draw for a compiling pipeline, no draw waits for one and the
// startup map's sky light recapture is done, or web.ReadyHoldMaxSeconds (5 s desktop tier, 2.5 s mobile tier).

#pragma once

#include "CoreMinimal.h"

class WASMPAGE_API FWasmPageBridge
{
public:
	/** Says the game is ready now (once; later calls do nothing). Game thread. */
	static void MarkReady();

	/** True once the ready signal went out. */
	static bool IsReady();

	/** When the ready signal went out (FPlatformTime::Seconds()); 0 before it. */
	static double ReadySeconds();

	/** Keeps the default rule from sending the ready signal until every hold is released. Game thread. */
	static void HoldReady(FName Reason);
	static void ReleaseReady(FName Reason);

	/** Dispatches a page event with no detail. EventName must be a string literal (the page reads it later, on the browser's
	 *  main thread). */
	static void DispatchEvent(const char* EventName);

	/** Dispatches 'ue-exit' {code}: the page shows its end card (code 0) or an error card. The bridge sends it at engine exit. */
	static void DispatchExit(int32 Code);

	/** Dispatches 'ue-exit' {code, message, question}: the end card says why the engine exited (Message, e.g. the message box
	 *  it exited on; empty: the plain end card). bQuestion: the message asked a question the page could not show. Once. */
	static void DispatchExit(int32 Code, const FString& Message, bool bQuestion);

	/** Dispatches 'ue-hold' {capMs}: after the ready signal the page keeps its cover up until 'ue-settled', at most capMs (plus 1 s). */
	static void DispatchHold(int32 MaxMs);

	/** Dispatches 'ue-settled' {heldMs, reason}: the pipeline hold ended. Reason ("settled" or "cap") must be a string literal. */
	static void DispatchSettled(int32 HeldMs, const char* Reason);

	/** Dispatches a page event with detail {fraction}. EventName must be a string literal. */
	static void DispatchProgress(const char* EventName, double Fraction);
};
