// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HttpFwd.h"
// Not forward-declared: FUnrealCanvasVisionImage is a by-value element of this interface's arrays, so every
// caller needs it complete anyway and a forward declaration would only move the include to them.
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasLlmRequest.h"

/**
 * One Claude Messages call, with no document anywhere in sight.
 *
 * The same split FUnrealCanvasExecutionDriver has against FUnrealCanvasRunCoordinator, and for the same reason:
 * there are two hosts for this call and only one of them owns a canvas JSON document. FUnrealCanvasLlmRun
 * runs an `llm` node in the Slate graph editor and records a `versions[]` entry on it;
 * UUnrealCanvasBoardGenerator runs one as a Canvas characteristic, where the document is a `.uasset` the
 * Canvas framework owns and the answer lands in an FValueStore. Everything they share is here --
 * credentials, headers, the POST, and reading the text back out -- and everything document-shaped
 * stays with the host, because in the Canvas world "record the result" is one framework call and not
 * three.
 *
 * Worth naming what this closes: the convergence plan recorded LLM as "blocked server-side and no UE
 * client can run it", with two ways out -- an `llm` service schema in the server, or a Claude
 * client inside the editor. This is the second, and it is deliberately the *whole* second one rather
 * than a Slate-only version of it, because an `llm` node that runs in one host and refuses in the
 * other is a worse answer than either.
 *
 * Game thread only. Nothing here blocks: `Send` returns immediately and answers later.
 */
namespace UnrealCanvasLlmTransport
{
	/** Where a Claude call goes and what authorises it. */
	struct UNREALCANVASCLIENT_API FAuth
	{
		FString Url;

		/** Including `Content-Type`, so a caller sets exactly these and nothing else. Carries a secret;
		 *  never log this map. */
		TMap<FString, FString> Headers;
	};

	/**
	 * Resolve the credentials for a Claude call.
	 *
	 * **UE editor settings first, and that is the origin rather than a fallback.** The key is entered
	 * in the Anthropic service plugin's settings (`/Script/AnthropicService.AnthropicServiceSettings`
	 * in `GEditorPerProjectIni`); UnrealCanvasBridge's only role is to copy it into
	 * `{Project}/Intermediate/<KeysFileName>` so the server can hand it to the *web* frontend,
	 * which has no way to read a UE ini. This editor does, so reading it here needs no server, needs
	 * no file, and never puts a plaintext key on a socket.
	 *
	 * Falls back to `GET /api/config/keys` for a dev setup where the key never came from UE at all --
	 * a `.env`, or the server's keystore. That is why this can complete asynchronously.
	 *
	 * Not cached. A GET to localhost costs less than a stale key does, and the ini read costs nothing,
	 * so a key changed in settings mid-session takes effect on the next run.
	 *
	 * OnDone fires exactly once, and fires INLINE when the ini answered -- which is the normal case in
	 * an editor session.
	 */
	UNREALCANVASCLIENT_API void ResolveAuth(TFunction<void(bool bSuccess, const FAuth& Auth, const FText& Error)> OnDone);

	/** What one call came back with. */
	struct UNREALCANVASCLIENT_API FReply
	{
		bool bSuccess = false;

		/** The first `content[]` block of type `text`, as the web reads it. */
		FString Text;

		/** Set on failure, and fit to show a user: the provider's own message where it gave one. */
		FText Error;
	};

	/**
	 * Encode a request's images for the wire, or fail naming the file that could not be prepared.
	 *
	 * Shared rather than left to each host because the ANSWER to a failure is shared: refuse the run.
	 * A model shown two of three images answers confidently about the two, and the prompt very likely
	 * refers to the third by name. `UnrealCanvasImageDecode::EncodeForVision` only fails for a file that is
	 * missing, empty, or of a type no vision API accepts -- so every failure here has an action
	 * attached, and naming the file is most of that action.
	 *
	 * Synchronous, and that is affordable: under the 5 MiB ceiling this is a base64 of bytes already
	 * on disk, and only an oversized image pays a decode.
	 */
	UNREALCANVASCLIENT_API bool EncodeImages(
		const FUnrealCanvasLlmRequest& Request,
		TArray<FUnrealCanvasVisionImage>& OutEncoded,
		FText& OutError);

	/**
	 * Resolve credentials, POST the request, and hand back the reply.
	 *
	 * `OnDone` fires exactly once, on the game thread, and may fire on a later tick -- including for
	 * failures, since credential resolution can need a round trip.
	 *
	 * The returned handle is valid only once the request has actually been issued, so it is delivered
	 * through `OnIssued` rather than returned: a caller that wants to cancel has to wait for the
	 * dispatch anyway, and returning a handle that is null "sometimes" is how a cancel silently
	 * becomes a no-op. `OnIssued` may never fire, which is exactly the case where there is nothing to
	 * cancel.
	 */
	UNREALCANVASCLIENT_API void Send(
		const FUnrealCanvasLlmRequest& Request,
		const TArray<FUnrealCanvasVisionImage>& Encoded,
		TFunction<void(const FReply&)> OnDone,
		TFunction<void(FHttpRequestPtr)> OnIssued = nullptr);
}
