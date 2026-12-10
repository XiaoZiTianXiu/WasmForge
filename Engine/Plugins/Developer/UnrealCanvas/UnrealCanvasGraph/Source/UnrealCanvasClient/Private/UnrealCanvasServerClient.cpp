// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasServerClient.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "HttpManager.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasServiceRegistry.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasServerClient"

namespace
{
	const TCHAR* const DefaultBaseUrl = TEXT("http://localhost:7777");

	/** Resolution order: command line, environment, default. See FUnrealCanvasServerClient::GetBaseUrl.
	 *  bOutExplicit reports whether one of the first two answered -- the two sources a launcher
	 *  push must not override. */
	FString ResolveBaseUrl(bool& bOutExplicit)
	{
		bOutExplicit = true;

		FString Url;
		if (FParse::Value(FCommandLine::Get(), TEXT("UnrealCanvasServerUrl="), Url) && !Url.IsEmpty())
		{
			return Url;
		}

		Url = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_SERVER_URL"));
		if (!Url.IsEmpty())
		{
			return Url;
		}

		bOutExplicit = false;
		return DefaultBaseUrl;
	}

	/** Builds a configured request. Body empty means no payload, which is what a GET wants. */
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> MakeRequest(
		const FString& Url, const TCHAR* Verb, const FString& Body)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(Url);
		Request->SetVerb(Verb);
		Request->SetHeader(TEXT("Accept"), TEXT("application/json"));

		if (!Body.IsEmpty())
		{
			Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
			// UTF-8 rather than SetContentAsString's default: prompts are user text and routinely
			// carry non-ASCII, and the server reads the body as UTF-8 unconditionally.
			FTCHARToUTF8 Utf8(*Body);
			TArray<uint8> Payload;
			Payload.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Request->SetContent(MoveTemp(Payload));
		}

		return Request;
	}

	/** Turns a finished request into an FUnrealCanvasResponse, JSON parsed when the body is an object.
	 *
	 *  bConnectedSuccessfully is the only thing that separates "nothing is listening" from "the
	 *  server said no", and they need completely different words in front of a user.
	 *
	 *  bParseJson false is for a route whose body is not JSON at all -- the SSE stream from
	 *  /api/services/execute. Without it a perfectly good 200 reads as BadResponse, and the caller
	 *  would have to un-learn a failure this function invented. */
	FUnrealCanvasResponse MakeResponse(
		const FString& Url, FHttpResponsePtr HttpResponse, bool bConnectedSuccessfully, bool bParseJson = true)
	{
		FUnrealCanvasResponse Result;

		if (!bConnectedSuccessfully || !HttpResponse.IsValid())
		{
			Result.Error = EUnrealCanvasRequestError::Unreachable;
			Result.ErrorText = FText::Format(
				LOCTEXT("Unreachable", "Could not reach the server at {0}. Is it running?"),
				FText::FromString(Url));
			return Result;
		}

		Result.StatusCode = HttpResponse->GetResponseCode();
		Result.Body = HttpResponse->GetContentAsString();

		if (!EHttpResponseCodes::IsOk(Result.StatusCode))
		{
			Result.Error = EUnrealCanvasRequestError::HttpStatus;
			// The body is the server's own explanation ("canvas not found", "invalid canvas id"),
			// so it belongs in the message rather than a generic status string.
			Result.ErrorText = FText::Format(
				LOCTEXT("HttpStatus", "The server returned {0} for {1}: {2}"),
				FText::AsNumber(Result.StatusCode),
				FText::FromString(Url),
				FText::FromString(Result.Body.Left(512)));
			return Result;
		}

		if (!bParseJson)
		{
			Result.bSuccess = true;
			return Result;
		}

		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Result.Body);
		if (!FJsonSerializer::Deserialize(Reader, Result.Json) || !Result.Json.IsValid())
		{
			Result.Error = EUnrealCanvasRequestError::BadResponse;
			Result.ErrorText = FText::Format(
				LOCTEXT("BadJson", "The server returned a 200 from {0} that is not a JSON object."),
				FText::FromString(Url));
			return Result;
		}

		Result.bSuccess = true;
		return Result;
	}

	/** Issues a request and reports its outcome exactly once. Returns the request so a caller that
	 *  needs to abandon the response later can; null when dispatch itself failed. */
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> SendAsync(
		const FString& Url, const TCHAR* Verb, const FString& Body, bool bParseJson, FOnUnrealCanvasResponse OnDone)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = MakeRequest(Url, Verb, Body);

		Request->OnProcessRequestComplete().BindLambda(
			[Url, bParseJson, OnDone](FHttpRequestPtr, FHttpResponsePtr HttpResponse, bool bConnectedSuccessfully)
			{
				const FUnrealCanvasResponse Result = MakeResponse(Url, HttpResponse, bConnectedSuccessfully, bParseJson);
				if (!Result.bSuccess)
				{
					UE_LOGF(LogUnrealCanvasClient, Warning, "[UnrealCanvasClient] %ls", *Result.ErrorText.ToString());
				}
				OnDone.ExecuteIfBound(Result);
			});

		if (!Request->ProcessRequest())
		{
			FUnrealCanvasResponse Result;
			Result.Error = EUnrealCanvasRequestError::Unreachable;
			Result.ErrorText = FText::Format(
				LOCTEXT("DispatchFailed", "Could not issue a request to {0}."), FText::FromString(Url));
			OnDone.ExecuteIfBound(Result);
			return nullptr;
		}

		return Request;
	}

	/** Issues a request and pumps HTTP until it finishes. Automation and commandlets only -- see the
	 *  caveat on GetJsonBlocking. */
	FUnrealCanvasResponse SendBlocking(
		const FString& Url, const TCHAR* Verb, const FString& Body, float TimeoutSeconds)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = MakeRequest(Url, Verb, Body);
		Request->SetTimeout(TimeoutSeconds);

		bool bDone = false;
		FUnrealCanvasResponse Result;

		Request->OnProcessRequestComplete().BindLambda(
			[&bDone, &Result, Url](FHttpRequestPtr, FHttpResponsePtr HttpResponse, bool bConnectedSuccessfully)
			{
				Result = MakeResponse(Url, HttpResponse, bConnectedSuccessfully);
				bDone = true;
			});

		if (!Request->ProcessRequest())
		{
			Result.Error = EUnrealCanvasRequestError::Unreachable;
			Result.ErrorText = FText::Format(
				LOCTEXT("DispatchFailed", "Could not issue a request to {0}."), FText::FromString(Url));
			return Result;
		}

		// Nothing else pumps HTTP in a commandlet or an automation run, so drive it here. The
		// wall-clock deadline is a backstop for the case where the request never completes at all;
		// SetTimeout above is what normally ends a hung connection.
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds + 1.0;
		while (!bDone && FPlatformTime::Seconds() < Deadline)
		{
			FHttpModule::Get().GetHttpManager().Tick(0.01f);
			FPlatformProcess::Sleep(0.01f);
		}

		if (!bDone)
		{
			// Drop our callback before returning: it captures locals by reference, and a late
			// completion would write through dangling pointers.
			Request->CancelRequest();
			Request->OnProcessRequestComplete().Unbind();

			Result.Error = EUnrealCanvasRequestError::Cancelled;
			Result.ErrorText = FText::Format(
				LOCTEXT("BlockingTimeout", "Request to {0} did not complete within {1} seconds."),
				FText::FromString(Url),
				FText::AsNumber(TimeoutSeconds));
		}

		return Result;
	}
}

FUnrealCanvasServerClient& FUnrealCanvasServerClient::Get()
{
	static FUnrealCanvasServerClient Instance;
	return Instance;
}

FUnrealCanvasServerClient::FUnrealCanvasServerClient()
{
	SetBaseUrl(ResolveBaseUrl(bExplicitBaseUrl));
	UE_LOGF(LogUnrealCanvasClient, Log, "[UnrealCanvasClient] Server base URL: %ls%ls", *BaseUrl,
		bExplicitBaseUrl ? TEXT(" (explicit)") : TEXT(" (default; a launched server may adopt over it)"));
}

void FUnrealCanvasServerClient::AdoptLaunchedServerUrl(const FString& InBaseUrl)
{
	if (bExplicitBaseUrl)
	{
		UE_LOGF(LogUnrealCanvasClient, Log,
			"[UnrealCanvasClient] Keeping explicit base URL %ls (launched server announced %ls).",
			*BaseUrl, *InBaseUrl);
		return;
	}
	SetBaseUrl(InBaseUrl);
	UE_LOGF(LogUnrealCanvasClient, Log, "[UnrealCanvasClient] Adopted launched server at %ls", *BaseUrl);
}

void FUnrealCanvasServerClient::SetBaseUrl(const FString& InBaseUrl)
{
	BaseUrl = InBaseUrl;
	while (BaseUrl.EndsWith(TEXT("/")))
	{
		BaseUrl.LeftChopInline(1);
	}
}

FString FUnrealCanvasServerClient::BuildUrl(const FString& Path) const
{
	// Tolerate a caller who forgot the leading slash rather than silently producing
	// "http://localhost:7777api/canvases", which fails as a confusing DNS error.
	return Path.StartsWith(TEXT("/")) ? BaseUrl + Path : BaseUrl + TEXT("/") + Path;
}

void FUnrealCanvasServerClient::GetJson(const FString& Path, FOnUnrealCanvasResponse OnDone)
{
	SendAsync(BuildUrl(Path), TEXT("GET"), FString(), /*bParseJson*/ true, MoveTemp(OnDone));
}

FUnrealCanvasResponse FUnrealCanvasServerClient::GetJsonBlocking(const FString& Path, float TimeoutSeconds)
{
	return SendBlocking(BuildUrl(Path), TEXT("GET"), FString(), TimeoutSeconds);
}

void FUnrealCanvasServerClient::PostJson(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone)
{
	SendAsync(BuildUrl(Path), TEXT("POST"), Body, /*bParseJson*/ true, MoveTemp(OnDone));
}

FUnrealCanvasResponse FUnrealCanvasServerClient::PostJsonBlocking(const FString& Path, const FString& Body, float TimeoutSeconds)
{
	return SendBlocking(BuildUrl(Path), TEXT("POST"), Body, TimeoutSeconds);
}

void FUnrealCanvasServerClient::PutJson(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone)
{
	SendAsync(BuildUrl(Path), TEXT("PUT"), Body, /*bParseJson*/ true, MoveTemp(OnDone));
}

FHttpRequestPtr FUnrealCanvasServerClient::PostStream(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone)
{
	// No SetTimeout: the default activity timeout is what should govern here, and the server's SSE
	// keep-alive comments refresh it. A wall-clock cap would kill a long generation's stream, which is
	// harmless to the generation but would report a failure that did not happen.
	return SendAsync(BuildUrl(Path), TEXT("POST"), Body, /*bParseJson*/ false, MoveTemp(OnDone));
}

void FUnrealCanvasServerClient::PostForBytes(
	const FString& Path,
	const FString& Body,
	TFunction<void(bool, const TArray<uint8>&, const FText&)> OnDone)
{
	const FString Url = BuildUrl(Path);
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = MakeRequest(Url, TEXT("POST"), Body);

	// Overrides MakeRequest's JSON default. The route may well be able to answer in either shape, and
	// asking for what we can actually use costs nothing.
	Request->SetHeader(TEXT("Accept"), TEXT("*/*"));

	Request->OnProcessRequestComplete().BindLambda(
		[Url, OnDone = MoveTemp(OnDone)](FHttpRequestPtr, FHttpResponsePtr HttpResponse, bool bConnectedSuccessfully)
		{
			// Reuses MakeResponse purely for its error wording, and ignores the Body it decoded: the
			// only case where that string is read is a failure, where the body IS the server's text
			// explanation. On success the bytes come from GetContent, untouched.
			const FUnrealCanvasResponse Meta = MakeResponse(Url, HttpResponse, bConnectedSuccessfully, /*bParseJson*/ false);
			if (!Meta.bSuccess)
			{
				UE_LOGF(LogUnrealCanvasClient, Warning, "[UnrealCanvasClient] %ls", *Meta.ErrorText.ToString());
				OnDone(false, TArray<uint8>(), Meta.ErrorText);
				return;
			}

			OnDone(true, HttpResponse->GetContent(), FText::GetEmpty());
		});

	if (!Request->ProcessRequest())
	{
		OnDone(
			false,
			TArray<uint8>(),
			FText::Format(LOCTEXT("DispatchFailed", "Could not issue a request to {0}."), FText::FromString(Url)));
	}
}

void FUnrealCanvasServerClient::FetchNodeKindManifest(
	TFunction<void(bool, FUnrealCanvasNodeKindManifest&&, const FText&)> OnDone)
{
	GetJson(TEXT("/api/meta/node-kinds"), FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			FUnrealCanvasNodeKindManifest Manifest;
			if (!Response.bSuccess)
			{
				OnDone(false, MoveTemp(Manifest), Response.ErrorText);
				return;
			}

			// Parse from the raw body, not from Response.Json: the manifest parser owns its own
			// schema-version and wiring-rule checks, and it must be the thing that rejects a
			// document this build does not understand.
			FText ParseError;
			if (!Manifest.ParseFromJson(Response.Body, ParseError))
			{
				OnDone(false, MoveTemp(Manifest), ParseError);
				return;
			}

			OnDone(true, MoveTemp(Manifest), FText::GetEmpty());
		}));
}

void FUnrealCanvasServerClient::FetchServiceRegistry(
	TFunction<void(bool, FUnrealCanvasServiceRegistry&&, const FText&)> OnDone)
{
	GetJson(TEXT("/api/services/registry"), FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			FUnrealCanvasServiceRegistry Registry;
			if (!Response.bSuccess)
			{
				OnDone(false, MoveTemp(Registry), Response.ErrorText);
				return;
			}

			// From the raw body for the same reason the manifest is: the registry parser owns the two
			// client-side projections (the Auto aspect ratio, the legacy video params) and applies one
			// of them during the parse, so it has to be the thing that reads the document.
			FText ParseError;
			if (!Registry.ParseFromJson(Response.Body, ParseError))
			{
				OnDone(false, MoveTemp(Registry), ParseError);
				return;
			}

			OnDone(true, MoveTemp(Registry), FText::GetEmpty());
		}));
}

void FUnrealCanvasServerClient::FetchStrictApproval(
	TFunction<void(bool, bool, const FText&)> OnDone)
{
	GetJson(TEXT("/api/project"), FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			if (!Response.bSuccess)
			{
				// No project config: the route answers a literal `null`, which is a 200 with a body that
				// is not an object. That is not a failure and must not read as one -- it is the answer
				// "no project, therefore permissive", and it is what a dev-mode server always says.
				if (Response.StatusCode == 200 && Response.Body.TrimStartAndEnd() == TEXT("null"))
				{
					OnDone(true, false, FText::GetEmpty());
					return;
				}

				OnDone(false, false, Response.ErrorText);
				return;
			}

			bool bStrict = false;
			Response.Json->TryGetBoolField(TEXT("strictApproval"), bStrict);
			OnDone(true, bStrict, FText::GetEmpty());
		}));
}

bool FUnrealCanvasServerClient::ParseCanvasList(
	const TSharedPtr<FJsonObject>& Root, TArray<FUnrealCanvasBoardListItem>& OutCanvases, FText& OutError)
{
	OutCanvases.Reset();

	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!Root.IsValid() || !Root->TryGetArrayField(TEXT("canvases"), Items) || !Items)
	{
		OutError = LOCTEXT("NoCanvasesField", "Canvas list response has no 'canvases' array.");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Item.IsValid() || !Item->TryGetObject(Obj) || !Obj)
		{
			continue;
		}

		FUnrealCanvasBoardListItem Entry;
		if (!(*Obj)->TryGetStringField(TEXT("canvasId"), Entry.CanvasId) || Entry.CanvasId.IsEmpty())
		{
			// A row with no id cannot be opened, so it is not a canvas as far as this client is
			// concerned. Skipping beats surfacing an entry that fails the moment it is clicked.
			continue;
		}

		(*Obj)->TryGetStringField(TEXT("name"), Entry.Name);
		if (Entry.Name.IsEmpty())
		{
			Entry.Name = Entry.CanvasId;
		}

		// Null is a real value here and means "unreadable mtime", not "the epoch".
		double UpdatedAtMs = 0.0;
		if ((*Obj)->TryGetNumberField(TEXT("updatedAtMs"), UpdatedAtMs))
		{
			Entry.UpdatedAtMs = static_cast<uint64>(UpdatedAtMs);
		}

		FString Visibility;
		(*Obj)->TryGetStringField(TEXT("visibility"), Visibility);
		Entry.bPrivate = Visibility.Equals(TEXT("private"), ESearchCase::IgnoreCase);

		(*Obj)->TryGetBoolField(TEXT("canChangeVisibility"), Entry.bCanChangeVisibility);

		OutCanvases.Add(MoveTemp(Entry));
	}

	return true;
}

void FUnrealCanvasServerClient::FetchCanvasList(
	TFunction<void(bool, TArray<FUnrealCanvasBoardListItem>&&, const FText&)> OnDone)
{
	GetJson(TEXT("/api/canvases"), FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			TArray<FUnrealCanvasBoardListItem> Canvases;
			if (!Response.bSuccess)
			{
				OnDone(false, MoveTemp(Canvases), Response.ErrorText);
				return;
			}

			FText ParseError;
			if (!ParseCanvasList(Response.Json, Canvases, ParseError))
			{
				OnDone(false, MoveTemp(Canvases), ParseError);
				return;
			}

			OnDone(true, MoveTemp(Canvases), FText::GetEmpty());
		}));
}

bool FUnrealCanvasServerClient::ParseStorageRoots(
	const TSharedPtr<FJsonObject>& Root, TArray<FString>& OutRoots, FText& OutError)
{
	OutRoots.Reset();

	const TSharedPtr<FJsonObject>* Storage = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("storage"), Storage) || !Storage)
	{
		OutError = LOCTEXT("NoStorageBlock", "Project response has no 'storage' block.");
		return false;
	}

	// A runtime override disables every overlay for the session, after which the server reads layer 0
	// and nothing else. Honouring it means this client sees exactly the files the server would serve,
	// which is the only definition of "correct" that survives someone toggling it mid-session.
	bool bOverlaysDisabled = false;
	(*Storage)->TryGetBoolField(TEXT("overrideDisableOverlays"), bOverlaysDisabled);

	bool bSawAnyLayer = false;

	const TArray<TSharedPtr<FJsonValue>>* Layers = nullptr;
	if ((*Storage)->TryGetArrayField(TEXT("layers"), Layers) && Layers)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Layers)
		{
			const TSharedPtr<FJsonObject>* Layer = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Layer) || !Layer)
			{
				continue;
			}

			FString Path;
			if (!(*Layer)->TryGetStringField(TEXT("path"), Path) || Path.IsEmpty())
			{
				continue;
			}

			bSawAnyLayer = true;

			bool bReachable = true;
			(*Layer)->TryGetBoolField(TEXT("reachable"), bReachable);
			if (!bReachable)
			{
				// Named rather than dropped silently: an unmounted network overlay is the reason half a
				// canvas's thumbnails go missing, and without this line that is an unexplained blank.
				UE_LOGF(LogUnrealCanvasClient, Warning,
					"[UnrealCanvasClient] Storage layer '%ls' is unreachable; results stored there will not resolve.",
					*Path);
				continue;
			}

			OutRoots.Add(MoveTemp(Path));

			if (bOverlaysDisabled)
			{
				break;
			}
		}
	}

	// `root` is the fallback for a server old enough to report a single storage path and no stack. It
	// is deliberately NOT merged into a non-empty layer list: layer 0 already is the root, and adding
	// it back after it was filtered out for being unreachable would re-introduce the path the server
	// just said it cannot read.
	if (!bSawAnyLayer)
	{
		FString PrimaryRoot;
		if ((*Storage)->TryGetStringField(TEXT("root"), PrimaryRoot) && !PrimaryRoot.IsEmpty())
		{
			OutRoots.Add(MoveTemp(PrimaryRoot));
		}
	}

	if (OutRoots.IsEmpty())
	{
		OutError = bSawAnyLayer
			? LOCTEXT("NoReachableLayer", "Every storage layer the server reported is unreachable.")
			: LOCTEXT("NoStorageRoot", "Project response names no storage root.");
		return false;
	}

	return true;
}

bool FUnrealCanvasServerClient::ParseStorageRootFromPaths(
	const TSharedPtr<FJsonObject>& Root, TArray<FString>& OutRoots, FText& OutError)
{
	OutRoots.Reset();

	FString PrimaryRoot;
	if (!Root.IsValid() || !Root->TryGetStringField(TEXT("storageProjectRoot"), PrimaryRoot) || PrimaryRoot.IsEmpty())
	{
		OutError = LOCTEXT("NoPathsStorageRoot",
			"The server has no active project and did not report a storage root either, so result "
			"files cannot be read from disk.");
		return false;
	}

	OutRoots.Add(MoveTemp(PrimaryRoot));
	return true;
}

void FUnrealCanvasServerClient::FetchStorageRoots(
	TFunction<void(bool, TArray<FString>&&, const FText&)> OnDone)
{
	// Captured by the inner request too, so the shared state has to outlive this call rather than
	// live on the stack of the first response.
	TSharedRef<TFunction<void(bool, TArray<FString>&&, const FText&)>> Done =
		MakeShared<TFunction<void(bool, TArray<FString>&&, const FText&)>>(MoveTemp(OnDone));

	GetJson(TEXT("/api/project"), FOnUnrealCanvasResponse::CreateLambda(
		[this, Done](const FUnrealCanvasResponse& Response)
		{
			TArray<FString> Roots;

			if (!Response.bSuccess)
			{
				// Developer mode answers this route with a literal `null`, which arrives as a 200 whose
				// body is not an object -- indistinguishable from a malformed response unless it is
				// checked for by name. Nothing is broken in that case: the server still has a real store,
				// it just has no project config, so ask the route that reports the store directly.
				if (Response.StatusCode == 200 && Response.Body.TrimStartAndEnd() == TEXT("null"))
				{
					GetJson(TEXT("/api/config/paths"), FOnUnrealCanvasResponse::CreateLambda(
						[Done](const FUnrealCanvasResponse& PathsResponse)
						{
							TArray<FString> PathRoots;

							if (!PathsResponse.bSuccess)
							{
								(*Done)(false, MoveTemp(PathRoots), PathsResponse.ErrorText);
								return;
							}

							FText PathsError;
							if (!ParseStorageRootFromPaths(PathsResponse.Json, PathRoots, PathsError))
							{
								(*Done)(false, MoveTemp(PathRoots), PathsError);
								return;
							}

							(*Done)(true, MoveTemp(PathRoots), FText::GetEmpty());
						}));
					return;
				}

				(*Done)(false, MoveTemp(Roots), Response.ErrorText);
				return;
			}

			FText ParseError;
			if (!ParseStorageRoots(Response.Json, Roots, ParseError))
			{
				(*Done)(false, MoveTemp(Roots), ParseError);
				return;
			}

			(*Done)(true, MoveTemp(Roots), FText::GetEmpty());
		}));
}

void FUnrealCanvasServerClient::FetchCanvasDocument(
	const FString& CanvasId, TFunction<void(bool, const FString&, const FText&)> OnDone)
{
	GetJson(FString::Printf(TEXT("/api/canvas/%s"), *CanvasId), FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			// Deliberately hands back Response.Body rather than re-serialising Response.Json. A
			// round-trip through FJsonObject drops nothing today, but it is exactly the habit that
			// breaks coexistence with the web UI the first time it does -- see FUnrealCanvasBoardDoc.
			OnDone(Response.bSuccess, Response.Body, Response.ErrorText);
		}));
}

#undef LOCTEXT_NAMESPACE
