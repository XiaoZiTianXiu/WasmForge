// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "UnrealCanvasRunRequest.h"

/**
 * The server's execution routes, and the one-field body that four of them take.
 *
 * Shared rather than repeated per translation unit. The coordinator and the driver both speak this
 * route set, and holding two copies of it is not only a duplication -- it is a build break waiting
 * for the day a unity blob happens to pair the two files, because two anonymous namespaces defining
 * the same names in one translation unit is a redefinition, not an overload.
 *
 * **Persist is the CLIENT's job here, and that is now a choice rather than the only option.**
 *
 * It was not a choice when this was written. Both clients used to POST `/api/services/persist` to
 * turn a finished execution into a stored result, the server had no such handler, and that POST
 * 404'd -- reporting failure on a generation the provider had already billed for and written to
 * disk. Outputs arrive ONE way, on the `done` event of an execution's SSE stream, and `ack`'s own
 * doc-comment says so from the other side: "the client has persisted the result". `AttachPath` is how
 * a client that dropped the original stream gets those outputs back; see
 * FUnrealCanvasExecutionOutcome::ParseExecutionStream.
 *
 * **The handler exists now** -- `POST /api/services/persist`, server commit `ca97692d`
 * ("Phase R.2: server-side result persistence"), registered in `main.rs`. It is **not on main**: it
 * lives on the branches this port is built against, so a server built from `main` still 404s
 * it, as does any already-running one. Nothing here calls it yet, deliberately -- adopting it is a
 * real change and not a rename, because the server's version stores the blobs, writes the index
 * entry, and returns a document carrying `thumbnail` and `bodyPreview`. That last part is what a
 * Canvas-native video run has no other way to get: it is the poster frame the strip draws, and the
 * reason a video generated on Canvas today shows a bare version number. See FUnrealCanvasArtifact::CacheEntry.
 */
namespace UnrealCanvasRoutes
{
	inline const TCHAR* const ExecutePath = TEXT("/api/services/execute");
	inline const TCHAR* const ListPath = TEXT("/api/services/executions/list");
	inline const TCHAR* const AttachPath = TEXT("/api/services/attach");
	inline const TCHAR* const AckPath = TEXT("/api/services/ack");
	inline const TCHAR* const CancelPath = TEXT("/api/services/cancel");

	/** `{"execution_id":"…"}`, built through the writer rather than Printf. The id is a UUID this
	 *  code minted in the common case and the server's own in the adopted one, so neither needs
	 *  escaping today -- but a body assembled by string concatenation is a body that breaks the first
	 *  time someone hands it something it did not expect. */
	inline FString ExecutionIdBody(const FString& ExecutionId)
	{
		TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("execution_id"), ExecutionId);
		return FUnrealCanvasRunRequest::ToCompactString(Body);
	}
}
