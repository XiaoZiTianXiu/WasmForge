// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Unreal Canvas's EAP usage telemetry sink.
 *
 * The server writes batches to stdout as `<ServerEventSentinel> {"event":"telemetry",
 * "records":[...]}`; FUnrealCanvasBridgeModule::HandleStructuredEvent routes them here,
 * and this is the ONLY place in the whole chain that sends anything anywhere. It
 * sends through FEngineAnalytics — the editor's own provider, already configured
 * and already carrying the user's analytics consent — so an opted-out user's
 * events are dropped here and the Unreal Canvas app needs no consent branch of its own.
 *
 * ONE event name with ONE fixed attribute set (see EVENT_NAME / the allowlist in
 * the .cpp). Every Unreal Canvas usage fact is a value of `EventType`/`Action`, never a
 * new column and never a new event name, so the analytics database needs a single
 * schema. The attribute allowlist here is what actually enforces that: an
 * attribute the Unreal Canvas app invents is dropped, not forwarded, so no frontend
 * change can add a database column.
 *
 * Design + question→query mapping:
 * docs/superpowers/specs/2026-08-28-eap-telemetry-design.md in the web frontend repo
 */
class FUnrealCanvasBridgeTelemetry
{
public:
	/** The one analytics event name Unreal Canvas ever records. */
	static const TCHAR* EventName();

	/**
	 * Record every record in a `telemetry` sentinel payload.
	 *
	 * `Payload` is the parsed sentinel object; its `records` array holds the
	 * events. Silently does nothing when analytics is unavailable (user opted
	 * out, or a commandlet with no provider) — telemetry must never be able to
	 * make a Unreal Canvas session worse.
	 *
	 * @return how many records were forwarded to the provider.
	 */
	static int32 RecordBatch(const TSharedPtr<FJsonObject>& Payload);
};
