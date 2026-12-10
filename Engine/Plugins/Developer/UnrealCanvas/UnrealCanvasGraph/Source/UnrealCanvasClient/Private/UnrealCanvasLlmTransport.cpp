// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLlmTransport.h"

#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasServerClient.h"
#include "Misc/ConfigCacheIni.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasLlmTransport"

namespace
{
	/** Mirroring `src/lib/llm/claudeMessage.ts`. */
	const TCHAR* const LlmAnthropicUrl = TEXT("https://api.anthropic.com/v1/messages");

	const TCHAR* const LlmAnthropicVersion = TEXT("2023-06-01");

	/** The server's view of the keys, and the fallback for a dev setup whose key came from a `.env`
	 *  rather than from UE settings. Not in UnrealCanvasServiceRoutes.h: that file is the execution route set,
	 *  and this is the only caller of this one. */
	const TCHAR* const LlmKeysPath = TEXT("/api/config/keys");

	/**
	 * How long to let one call run.
	 *
	 * UE's default HTTP timeout is a shared config value tuned for the small requests the engine
	 * usually makes, and a vision call carrying several images against a large max_tokens legitimately
	 * takes minutes. Set explicitly rather than inherited so a project lowering `HttpTimeout` for its
	 * own traffic cannot start failing LLM nodes mid-answer.
	 */
	constexpr float LlmRequestTimeoutSeconds = 300.f;

	/** Enough of a provider error body to diagnose it, and not enough to fill a tooltip with JSON. */
	constexpr int32 LlmMaxErrorBodyChars = 400;

	UnrealCanvasLlmTransport::FAuth MakeDirectAuth(const FString& Key)
	{
		UnrealCanvasLlmTransport::FAuth Auth;
		Auth.Url = LlmAnthropicUrl;
		Auth.Headers.Add(TEXT("x-api-key"), Key);
		Auth.Headers.Add(TEXT("anthropic-version"), LlmAnthropicVersion);
		Auth.Headers.Add(TEXT("Content-Type"), TEXT("application/json"));
		return Auth;
	}

	/** The web's own no-key message, minus its `.env` half -- an editor user has no `.env` and the UE
	 *  settings page is the answer they can act on. */
	FText NoLlmKeyError()
	{
		return LOCTEXT("NoKey",
			"No Claude API key is configured. Set one in Project Settings -> Plugins -> Anthropic "
			"Service, or in the server's environment.");
	}

	/**
	 * The provider's own account of a failure, when it gave one.
	 *
	 * Anthropic answers a bad request with `{"error":{"type":…,"message":…}}`, and that message names
	 * the actual problem ("max_tokens: 200000 > 64000 which is the maximum") where the status code says
	 * only "400". Falls back to a trimmed body, because an unparseable body is still evidence.
	 */
	FText DescribeLlmHttpFailure(int32 StatusCode, const FString& Body)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
		if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
		{
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (Root->TryGetObjectField(TEXT("error"), Error) && Error)
			{
				const FString Message = UnrealCanvasJson::ReadString(*Error, TEXT("message"));
				if (!Message.IsEmpty())
				{
					return FText::Format(
						LOCTEXT("ProviderErrorFmt", "The model refused this request: {0}"),
						FText::FromString(Message));
				}
			}
		}

		FString Trimmed = Body.TrimStartAndEnd();
		if (Trimmed.Len() > LlmMaxErrorBodyChars)
		{
			Trimmed = Trimmed.Left(LlmMaxErrorBodyChars) + TEXT("...");
		}

		return Trimmed.IsEmpty()
			? FText::Format(LOCTEXT("HttpStatusFmt", "The model call failed (HTTP {0})."), StatusCode)
			: FText::Format(
				LOCTEXT("HttpStatusBodyFmt", "The model call failed (HTTP {0}): {1}"),
				StatusCode, FText::FromString(Trimmed));
	}
}

void UnrealCanvasLlmTransport::ResolveAuth(TFunction<void(bool, const FAuth&, const FText&)> OnDone)
{
	// The origin. See the header: UnrealCanvasBridge reads exactly this setting and copies it to a
	// file so the *web* frontend can have it, and this editor is the process it was entered in.
	const FString AnthropicSection = TEXT("/Script/AnthropicService.AnthropicServiceSettings");
	FString AnthropicDirectKey;

	if (GConfig)
	{
		GConfig->GetString(*AnthropicSection, TEXT("APIKey"), AnthropicDirectKey, GEditorPerProjectIni);
	}

	if (!AnthropicDirectKey.IsEmpty())
	{
		OnDone(true, MakeDirectAuth(AnthropicDirectKey), FText::GetEmpty());
		return;
	}

	// Nothing in UE settings. The key may still exist -- the server reads a `.env` and its own
	// keystore, which is how the web UI works on a developer machine that never opened the settings
	// page. `reject_cross_site_browser` guards this route and passes a request with no `sec-fetch-site`
	// header, which is every request a UE HTTP client makes.
	FUnrealCanvasServerClient::Get().GetJson(LlmKeysPath, FOnUnrealCanvasResponse::CreateLambda(
		[OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
		{
			if (!Response.bSuccess || !Response.Json.IsValid())
			{
				// The server's failure is not the interesting one -- it is a *second* place the key was
				// not, and saying "the server is unreachable" here would send the user to fix the
				// wrong thing when the real answer is that no key is set anywhere.
				OnDone(false, FAuth(), NoLlmKeyError());
				return;
			}

			const FString ServerDirectKey = UnrealCanvasJson::ReadString(Response.Json, TEXT("anthropicApiKey"));
			if (!ServerDirectKey.IsEmpty())
			{
				OnDone(true, MakeDirectAuth(ServerDirectKey), FText::GetEmpty());
				return;
			}

			OnDone(false, FAuth(), NoLlmKeyError());
		}));
}

bool UnrealCanvasLlmTransport::EncodeImages(
	const FUnrealCanvasLlmRequest& Request,
	TArray<FUnrealCanvasVisionImage>& OutEncoded,
	FText& OutError)
{
	OutEncoded.Reset();
	OutEncoded.Reserve(Request.Images.Num());

	for (const FUnrealCanvasLlmImage& Image : Request.Images)
	{
		FUnrealCanvasVisionImage Vision;
		FString EncodeError;
		if (!UnrealCanvasImageDecode::EncodeForVision(Image.Path, Vision, EncodeError))
		{
			OutError = FText::Format(
				LOCTEXT("EncodeFailedFmt", "{0} could not be prepared for the model: {1}"),
				FText::FromString(Image.Label),
				FText::FromString(EncodeError));
			OutEncoded.Reset();
			return false;
		}
		OutEncoded.Add(MoveTemp(Vision));
	}

	return true;
}

void UnrealCanvasLlmTransport::Send(
	const FUnrealCanvasLlmRequest& Request,
	const TArray<FUnrealCanvasVisionImage>& Encoded,
	TFunction<void(const FReply&)> OnDone,
	TFunction<void(FHttpRequestPtr)> OnIssued)
{
	// Copied rather than captured by reference: credential resolution can take a round trip, and the
	// caller's request is a local on a stack that will be gone by then.
	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	FJsonSerializer::Serialize(Request.ToMessagesJson(Encoded), Writer);

	ResolveAuth(
		[Body = MoveTemp(Body), OnDone = MoveTemp(OnDone), OnIssued = MoveTemp(OnIssued)]
		(bool bAuthOk, const FAuth& Auth, const FText& AuthError)
		{
			if (!bAuthOk)
			{
				FReply Reply;
				Reply.Error = AuthError;
				OnDone(Reply);
				return;
			}

			const FHttpRequestRef Http = FHttpModule::Get().CreateRequest();
			Http->SetURL(Auth.Url);
			Http->SetVerb(TEXT("POST"));
			Http->SetTimeout(LlmRequestTimeoutSeconds);
			for (const TPair<FString, FString>& Header : Auth.Headers)
			{
				Http->SetHeader(Header.Key, Header.Value);
			}
			Http->SetContentAsString(Body);

			Http->OnProcessRequestComplete().BindLambda(
				[OnDone](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully)
				{
					FReply Reply;

					if (!bConnectedSuccessfully || !Response.IsValid())
					{
						// Also what a deliberate cancel looks like from here -- nothing at this layer can
						// tell the two apart, so a host that cancels has to remember that it did.
						Reply.Error = LOCTEXT("Unreachable",
							"The model could not be reached. Check the network connection and whether the "
							"Anthropic API is available from this machine.");
						OnDone(Reply);
						return;
					}

					const int32 StatusCode = Response->GetResponseCode();
					const FString BodyText = Response->GetContentAsString();

					if (!EHttpResponseCodes::IsOk(StatusCode))
					{
						Reply.Error = DescribeLlmHttpFailure(StatusCode, BodyText);
						OnDone(Reply);
						return;
					}

					TSharedPtr<FJsonObject> Root;
					const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyText);
					if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
					{
						Reply.Error = LOCTEXT("BadResponse", "The model answered with something that is not JSON.");
						OnDone(Reply);
						return;
					}

					// `data.content.find((b) => b.type === "text")?.text`, as the web reads it. A reply can
					// carry more than one block and the first text one is the answer; anything else in
					// there (a thinking block, a tool use) is not something this node asked for.
					for (const TSharedPtr<FJsonObject>& Block : UnrealCanvasJson::ReadObjectArray(Root, TEXT("content")))
					{
						if (Block.IsValid() && UnrealCanvasJson::ReadString(Block, TEXT("type")) == TEXT("text"))
						{
							Reply.Text = UnrealCanvasJson::ReadString(Block, TEXT("text"));
							break;
						}
					}

					if (Reply.Text.TrimStartAndEnd().IsEmpty())
					{
						// A deliberate divergence: the web records the empty string, which lands a result
						// that looks like a successful run and shows nothing. `stop_reason` usually says
						// why -- and `max_tokens` in particular is a setting the user can raise, which
						// makes this actionable rather than mysterious.
						const FString StopReason = UnrealCanvasJson::ReadString(Root, TEXT("stop_reason"));
						Reply.Error = StopReason.IsEmpty()
							? LOCTEXT("EmptyReply", "The model returned no text.")
							: FText::Format(
								LOCTEXT("EmptyReplyStopFmt", "The model returned no text (it stopped because: {0})."),
								FText::FromString(StopReason));
						OnDone(Reply);
						return;
					}

					Reply.bSuccess = true;
					OnDone(Reply);
				});

			// Never a header: they carry the key.
			UE_LOGF(LogUnrealCanvasClient, Verbose, "[llm] sending %d bytes", Body.Len());

			// Handed over BEFORE ProcessRequest, so a synchronous failure still finds a host that knows
			// about the handle -- and so a cancel arriving in the same frame has something to cancel.
			if (OnIssued)
			{
				OnIssued(Http);
			}

			Http->ProcessRequest();
		});
}

#undef LOCTEXT_NAMESPACE
