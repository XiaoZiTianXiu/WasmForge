// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveyManager.h"

#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/IConsoleManager.h"
#include "HttpModule.h"
#include "ISurveyAnalyticsSink.h"
#include "ISurveyContextProvider.h"
#include "ISurveyEndpointProvider.h"
#include "ISurveyTokenProvider.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Widgets/SNPSSurvey.h"
#include "SurveyAnswers.h"
#include "SurveyModel.h"
#include "SurveyTextSanitizer.h"
#include "SurveyResponseParser.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"

DEFINE_LOG_CATEGORY_STATIC(LogSurvey, Warning, All);

namespace UE::Survey::FSurveyManagerHelpers::Private
{
	const TCHAR* SurveyServiceSection = TEXT("SurveyService");

	const TCHAR* CompiledTargetPath = TEXT("/api/v1/unreal-engine/channel/survey/target");
	const TCHAR* CompiledInteractionsPath = TEXT("/api/v1/unreal-engine/interactions");
	const TCHAR* CompiledFallbackTargetUrl = TEXT("");
	const TCHAR* CompiledFallbackInteractionsUrl = TEXT("");

	FString GSurveyTargetUrl;
	FAutoConsoleVariableRef CVarSurveyTargetUrl(
		TEXT("Survey.TargetUrl"),
		GSurveyTargetUrl,
		TEXT("Full-URL override for POST /target. Empty => resolved from the live PRM service / [SurveyService] config."),
		ECVF_Default);

	FString GSurveyInteractionsUrl;
	FAutoConsoleVariableRef CVarSurveyInteractionsUrl(
		TEXT("Survey.InteractionsUrl"),
		GSurveyInteractionsUrl,
		TEXT("Full-URL override for POST /interactions. Empty => resolved from the live PRM service / [SurveyService] config."),
		ECVF_Default);

	FString ResolveSurveyPath(const TCHAR* PathKey, const TCHAR* CompiledPath)
	{
		FString Path;
		if (GConfig && GConfig->GetString(SurveyServiceSection, PathKey, Path, GEngineIni) && !Path.IsEmpty())
		{
			return Path;
		}
		return CompiledPath;
	}

	// Every resolved endpoint carries the user's Bearer token, so it must use a secure (TLS) scheme or the
	// credential leaks in cleartext.
	FString ResolveSurveyUrl(const ISurveyEndpointProvider* EndpointProvider, const FString& CVarValue, const TCHAR* PathKey, const TCHAR* CompiledPath, const TCHAR* CompiledFullUrl)	
	{
		if (!CVarValue.IsEmpty())
		{
			if (FGenericPlatformHttp::IsSecureProtocol(CVarValue).Get(false))
			{
				return CVarValue;
			}
			UE_LOGF(LogSurvey, Warning,
				"Survey: Ignoring non-https URL override '%ls' - the request carries a user token and must be https.",
				*CVarValue);
		}

		// Config paths may omit the leading slash; normalize once so the joins below can't produce "hostapi/...".
		FString Path = ResolveSurveyPath(PathKey, CompiledPath);
		if (!Path.StartsWith(TEXT("/")))
		{
			Path = TEXT("/") + Path;
		}
		if (EndpointProvider)
		{
			FString Host = FGenericPlatformHttp::GetUrlBase(EndpointProvider->GetLiveServiceBaseUrl());
			Host.RemoveFromEnd(TEXT("/"));
			if (!Host.IsEmpty())
			{
				const FString Url = Host + Path;
				if (FGenericPlatformHttp::IsSecureProtocol(Url).Get(false))
				{
					return Url;
				}
				UE_LOGF(LogSurvey, Warning,
					"Survey: PRM service base URL '%ls' isn't a secure (TLS) scheme - skipping it and trying the next source.", *Host);
			}
		}
		// Derive dev-vs-prod from the host's endpoint provider (the token's audience), not config: it picks the
		// [SurveyService <Env>] domain and blocks the compiled-in fallback below on prod.
		const bool bIsProdBackend = EndpointProvider && EndpointProvider->IsProdBackend();
		const FString EnvSection = FString::Printf(TEXT("%s %s"), SurveyServiceSection, bIsProdBackend ? TEXT("Prod") : TEXT("GameDev"));
		FString Domain;
		if (GConfig && GConfig->GetString(*EnvSection, TEXT("Domain"), Domain, GEngineIni) && !Domain.IsEmpty())
		{
			Domain.RemoveFromEnd(TEXT("/"));
			// Domain must be a bare host: an embedded scheme would compose a malformed URL.
			if (Domain.Contains(TEXT("://")))
			{
				UE_LOGF(LogSurvey, Warning,
					"Survey: [%ls] Domain '%ls' must be a bare host with no scheme - ignoring the config URL.", *EnvSection, *Domain);
			}
			else
			{
				FString Protocol;
				if (!GConfig->GetString(SurveyServiceSection, TEXT("Protocol"), Protocol, GEngineIni) || Protocol.IsEmpty())
				{
					Protocol = TEXT("https");
				}
				const FString Url = FString::Printf(TEXT("%s://%s%s"), *Protocol, *Domain, *Path);
				if (FGenericPlatformHttp::IsSecureProtocol(Url).Get(false))
				{
					return Url;
				}
				UE_LOGF(LogSurvey, Warning,
					"Survey: [SurveyService] Protocol '%ls' isn't a secure (TLS) scheme - ignoring the config URL.", *Protocol);
			}
		}
		else
		{
			UE_LOGF(LogSurvey, Warning,
				"Survey: [%ls] has no Domain, so the survey endpoint can't be resolved from config.", *EnvSection);
		}

		if (!bIsProdBackend && FGenericPlatformHttp::IsSecureProtocol(CompiledFullUrl).Get(false))
		{
			return CompiledFullUrl;
		}
		UE_LOGF(LogSurvey, Warning,
			"Survey: Could not resolve a survey endpoint - skipping the request.");
		return FString();
	}

	FString GetSurveyTargetUrl(const ISurveyEndpointProvider* EndpointProvider)
	{
		return ResolveSurveyUrl(EndpointProvider, GSurveyTargetUrl, TEXT("TargetPath"), CompiledTargetPath, CompiledFallbackTargetUrl);
	}

	FString GetSurveyInteractionsUrl(const ISurveyEndpointProvider* EndpointProvider)
	{
		return ResolveSurveyUrl(EndpointProvider, GSurveyInteractionsUrl, TEXT("InteractionsPath"), CompiledInteractionsPath, CompiledFallbackInteractionsUrl);
	}

	bool CanEverHostSurveyUI()
	{
		return !IsRunningCommandlet() && FApp::CanEverRender();
	}

	bool CanPresentSurveyUI()
	{
		return CanEverHostSurveyUI() && FSlateApplication::IsInitialized();
	}

	constexpr int32 MaxInteractionAttempts = 3;
	constexpr double CacheTtlMinutes = 30.0;

	// HTTP status at/above which a response is treated as a transient server error worth retrying (5xx).
	constexpr int32 HttpServerErrorThreshold = 500;

	// ISO 8601 UTC timestamp WITHOUT fractional seconds (e.g. "2026-06-11T17:44:32Z"), matching the spec
	// example (ToIso8601() emits a millisecond form the spec doesn't use).
	FString UtcTimestampSeconds()
	{
		return FDateTime::UtcNow().ToString(TEXT("%Y-%m-%dT%H:%M:%SZ"));
	}

	// Re-serialize a JSON object string with indentation (for the dev request preview). Returns the
	// input unchanged if it doesn't parse as an object.
	FString PrettyPrintJsonObject(const FString& Condensed)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Condensed);
		if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
		{
			FString Pretty;
			const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Pretty);
			if (FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
			{
				return Pretty;
			}
		}
		return Condensed;
	}

	// Human-readable preview of an outgoing POST (verb + URL + headers + pretty body). Used by both the
	// dev /target request preview and the /interactions failure log, so they show the same full picture.
	FString FormatHttpRequestPreview(const TCHAR* Url, const FString& AuthHeaderValue, const FString& Body)
	{
		return FString::Printf(
			TEXT("POST %s\n")
			TEXT("Content-Type: application/json\n")
			TEXT("Authorization: %s\n\n")
			TEXT("%s"),
			Url, *AuthHeaderValue, *PrettyPrintJsonObject(Body));
	}
}

TSharedRef<FSurveyManager> FSurveyManager::Get()
{
	static TSharedRef<FSurveyManager> Instance = MakeShared<FSurveyManager>();
	return Instance;
}

FSurveyManager::FSurveyManager() = default;

FSurveyManager::~FSurveyManager()
{
	UnInitialize();
}

void FSurveyManager::Initialize(const FSurveyProviders& Providers)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	if (bIsInitialized)
	{
		return;
	}

	if (!CanEverHostSurveyUI())
	{
		UE_LOGF(LogSurvey, Verbose, "Survey: This process has no UI (headless or commandlet), so survey init is skipped.");
		return;
	}

	if (!Providers.Token.IsValid() || !Providers.Context.IsValid() || !Providers.Analytics.IsValid() || !Providers.Endpoint.IsValid())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: Initialize was called without all four providers, so the survey system is disabled.");
		return;
	}

	TokenProvider = Providers.Token;
	ContextProvider = Providers.Context;
	AnalyticsSink = Providers.Analytics;
	EndpointProvider = Providers.Endpoint;
	
	TokenReadyHandle = TokenProvider->OnTokenReady().AddSP(this, &FSurveyManager::HandleTokenReady);
	TokenProvider->Initialize();

	// Advance per-user tenure counters once per session (sessionCount / first-use seed).
	ContextProvider->RegisterSessionStart();

	// Spec: periodically refresh content (every 30 min). Guarded so it never interrupts an on-screen
	// survey ("Do not re-call /target mid-survey") and no-ops without a token.
	RefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(this, &FSurveyManager::HandleRefreshTick),
		static_cast<float>(CacheTtlMinutes * 60.0));

	// Tear down during engine exit while everything we touch still exists. The static destructor runs far
	// later (after the ticker, Slate and other modules are gone), so it must find nothing left to do.
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddSP(this, &FSurveyManager::UnInitialize);
	
	bIsInitialized = true;
}

void FSurveyManager::UnInitialize()
{
	if (!bIsInitialized)
	{
		return;
	}
	
	if (EnginePreExitHandle.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
		EnginePreExitHandle.Reset();
	}

	if (RefreshTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RefreshTickerHandle);
		RefreshTickerHandle.Reset();
	}

	if (TokenProvider.IsValid())
	{
		TokenProvider->OnTokenReady().Remove(TokenReadyHandle);
		TokenProvider->Shutdown();
	}
	TokenReadyHandle.Reset();

	CloseActiveSurface();

	TokenProvider.Reset();
	ContextProvider.Reset();
	AnalyticsSink.Reset();
	EndpointProvider.Reset();

	bIsInitialized = false;
}

void FSurveyManager::HandleTokenReady()
{
	// Give async targeting inputs (the interim team-membership tenure) a chance to load before the
	// first fetch; the gate resolves immediately for providers that don't need it, and is bounded by a
	// timeout so a survey is never blocked. The periodic/post-answer refetches don't gate (already loaded).
	if (!ContextProvider.IsValid())
	{
		FetchSurvey();
		return;
	}

	TWeakPtr<FSurveyManager> WeakThis = AsWeak();
	ContextProvider->EnsureTenureReady([WeakThis]()
	{
		if (TSharedPtr<FSurveyManager> Pinned = WeakThis.Pin())
		{
			Pinned->FetchSurvey();
		}
	});
}

FString FSurveyManager::BuildTargetRequestBody(const FSurveyTargetingParameters& Params, const FString& ProductTag) const
{
	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	Writer->WriteObjectStart();
	{
		Writer->WriteObjectStart(TEXT("parameters"));
		Writer->WriteValue(TEXT("language"), Params.Language);

		if (Params.AllowedContentTypes.Num() > 0)
		{
			Writer->WriteArrayStart(TEXT("allowedContentTypes"));
			for (const FString& ContentType : Params.AllowedContentTypes)
			{
				Writer->WriteValue(ContentType);
			}
			Writer->WriteArrayEnd();
		}
		
		if (!Params.Country.IsEmpty())
		{
			Writer->WriteValue(TEXT("country"), Params.Country);
		}
		if (!Params.Platform.IsEmpty())
		{
			Writer->WriteValue(TEXT("platform"), Params.Platform);
		}
		if (Params.SessionCount != INDEX_NONE)
		{
			Writer->WriteValue(TEXT("sessionCount"), Params.SessionCount);
		}
		if (Params.DaysSinceFirstUse != INDEX_NONE)
		{
			Writer->WriteValue(TEXT("daysSinceFirstUse"), Params.DaysSinceFirstUse);
		}
		Writer->WriteValue(TEXT("isInternalEpicUser"), Params.bIsInternalEpicUser);
		Writer->WriteObjectEnd();

		Writer->WriteArrayStart(TEXT("tags"));
		Writer->WriteValue(ProductTag);
		Writer->WriteArrayEnd();
	}
	Writer->WriteObjectEnd();
	Writer->Close();
	return Body;
}

FString FSurveyManager::BuildInspectionRequestPreview(const FSurveyTargetingParameters& Params, const FString& ProductTag) const
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	// The Authorization value reflects the live user token (or a marker when none is available), so the
	// dev can verify the bearer format (eg1~...) and reproduce the call in curl. Keep the verb/URL/
	// header set in sync with FetchSurveyForInspection.
	const FString Token = TokenProvider.IsValid() ? TokenProvider->GetUserToken() : FString();
	const FString AuthValue = Token.IsEmpty() ? TEXT("Bearer <no user token>") : (TEXT("Bearer ") + Token);

	FString TargetUrl = GetSurveyTargetUrl(EndpointProvider.Get());
	if (TargetUrl.IsEmpty())
	{
		TargetUrl = TEXT("<no survey endpoint resolved>");
	}
	return FormatHttpRequestPreview(*TargetUrl, AuthValue, BuildTargetRequestBody(Params, ProductTag));
}

void FSurveyManager::FetchSurvey()
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	if (!CanEverHostSurveyUI())
	{
		return;
	}

	if (!TokenProvider.IsValid() || !ContextProvider.IsValid())
	{
		return;
	}

	const FString Token = TokenProvider->GetUserToken();
	if (Token.IsEmpty())
	{
		UE_LOGF(LogSurvey, Verbose, "Survey: no user token available, skipping /target.");
		return;
	}

	const FString TargetUrl = GetSurveyTargetUrl(EndpointProvider.Get());
	if (TargetUrl.IsEmpty())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: Couldn't resolve a /target endpoint, so the fetch is skipped.");
		return;
	}

	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(TargetUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	Request->SetContentAsString(BuildTargetRequestBody(ContextProvider->GetTargetingParameters(), ContextProvider->GetProductTag()));
	Request->OnProcessRequestComplete().BindSP(this, &FSurveyManager::HandleTargetResponse);
	Request->ProcessRequest();
}

void FSurveyManager::HandleTargetResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess)
{
	if (!bSuccess || !Response.IsValid())
	{
		// Silent failure: continue without a survey, never surface API errors to the editor UI.
		UE_LOGF(LogSurvey, Warning, "Survey: /target request failed.");
		return;
	}

	const int32 Code = Response->GetResponseCode();
	if (Code == EHttpResponseCodes::NoContent) // No survey eligible.
	{
		return;
	}
	if (!EHttpResponseCodes::IsOk(Code))
	{
		UE_LOGF(LogSurvey, Warning, "Survey: /target returned HTTP %d.", Code);
		return;
	}

	// Parse + present, recording the survey once shown. 
	PresentRawResponse(Response->GetContentAsString());
}

ESurveyPresentResult FSurveyManager::PresentRawResponse(const FString& ResponseBody)
{
	TSharedRef<FSurvey> Survey = MakeShared<FSurvey>();
	if (!FSurveyResponseParser::ParseTargetResponse(ResponseBody, *Survey))
	{
		// ParseTargetResponse returns false for both unparseable bodies and empty contentItems;
		// distinguish so the dev tool can report "no survey eligible" vs "parse failed".
		const bool bLooksLikeJson = ResponseBody.TrimStart().StartsWith(TEXT("{"));
		return bLooksLikeJson ? ESurveyPresentResult::NoSurvey : ESurveyPresentResult::ParseFailed;
	}

	// Surface is hardcoded to Toast for MVP. The placement's location (e.g. "toast") is already parsed into
	// Survey->Locations and SurfaceFromSurveyLocation() maps it to a surface; to go data-driven, swap the
	// assignment below for: SurfaceFromSurveyLocation(*Survey).
	// TODO(FORT-1121772): honor the response placement location once all spec surfaces (modal/slide-out) exist.
	const ESurveySurface Surface = ESurveySurface::Toast;
	if (!PresentSurvey(Survey, Surface))
	{
		return ESurveyPresentResult::NotPresented;
	}

	return ESurveyPresentResult::Presented;
}

ESurveySurface FSurveyManager::SurfaceFromSurveyLocation(const FSurvey& Survey) const
{
	// Backend-defined placement locations: "login", "modal", "slide-out", "toast". Use the first
	// declared location. SlideOut/Login are stub surfaces (PresentSurvey renders them as Toast for now).
	const FString Location = Survey.Locations.Num() > 0 ? Survey.Locations[0].ToLower() : FString();
	if (Location == TEXT("modal"))
	{
		return ESurveySurface::Window;
	}
	if (Location == TEXT("slide-out") || Location == TEXT("slideout"))
	{
		return ESurveySurface::SlideOut;
	}
	if (Location == TEXT("login"))
	{
		return ESurveySurface::Login;
	}
	return ESurveySurface::Toast; // "toast", empty, or anything we don't recognize yet
}

void FSurveyManager::FetchSurveyForInspection(const FSurveyTargetingParameters& Params, const FString& ProductTag, FOnSurveyRawResponse OnResult)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	const FString Token = TokenProvider.IsValid() ? TokenProvider->GetUserToken() : FString();
	if (Token.IsEmpty())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: no user token, cannot run inspection query.");
		OnResult.ExecuteIfBound(false, 0, TEXT("No user token available - sign in first."));
		return;
	}

	const FString TargetUrl = GetSurveyTargetUrl(EndpointProvider.Get());
	if (TargetUrl.IsEmpty())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: No /target endpoint could be resolved for inspection query.");
		OnResult.ExecuteIfBound(false, 0, TEXT("No survey endpoint could be resolved - check [SurveyService] config / PRM service."));
		return;
	}

	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(TargetUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	Request->SetContentAsString(BuildTargetRequestBody(Params, ProductTag));
	Request->OnProcessRequestComplete().BindLambda(
		[OnResult](FHttpRequestPtr, FHttpResponsePtr Response, bool bWasSuccessful)
		{
			if (!bWasSuccessful || !Response.IsValid())
			{
				OnResult.ExecuteIfBound(false, 0, TEXT("Request failed (network error)."));
				return;
			}
			OnResult.ExecuteIfBound(true, Response->GetResponseCode(), Response->GetContentAsString());
		});
	Request->ProcessRequest();
}

bool FSurveyManager::PresentSurvey(const TSharedRef<FSurvey>& Survey, ESurveySurface Surface)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	if (!CanPresentSurveyUI())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: PresentSurvey called with no live Slate application.");
		return false;
	}

	CloseActiveSurface(); // at most one survey on screen at a time

	const FString TrackingId = Survey->TrackingId;

	TSharedRef<SNPSSurvey> Host = SNew(SNPSSurvey).Survey(Survey);
	Host->OnCompleted.BindSP(this, &FSurveyManager::HandleSurveyCompleted);
	Host->OnDismissed.BindSP(this, &FSurveyManager::HandleSurveyDismissed);
	Host->OnRequestClose.BindSP(this, &FSurveyManager::CloseActiveSurface);

	if (Surface == ESurveySurface::Window)
	{
		TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(Survey->Name))
			.SizingRule(ESizingRule::Autosized)
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.AutoCenter(EAutoCenter::PreferredWorkArea) // size to content, centered on screen
			.HasCloseButton(false); // the host draws its own dismiss control
		Window->SetContent(Host);
		FSlateApplication::Get().AddWindow(Window);
		ActiveWindow = Window;
	}
	else
	{
		// Toast. Also the fallback for the not-yet-built stub surfaces (SlideOut, Login) -
		// TODO(FORT-1121772): give those their own presentation instead of rendering as a toast.
		FNotificationInfo Info(FText::GetEmpty());
		Info.bFireAndForget = false;
		Info.ExpireDuration = 0.0f;
		Info.FadeOutDuration = 0.5f;
		Info.bAllowThrottleWhenFrameRateIsLow = false;
		Info.ContentWidget = Host;
		ActiveNotification = FSlateNotificationManager::Get().AddNotification(Info);
	}

	if (!IsSurveyActive())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: Surface creation failed, so nothing was shown.");
		return false;
	}

	// Send the view interaction immediately on display (before the user interacts).
	SendViewInteraction(TrackingId);
	return true;
}

void FSurveyManager::HandleSurveyCompleted(const FSurveyAnswers& Answers)
{
	// Normalize any free text the user typed before it leaves the client (hygiene + length bound; see
	// SurveyTextSanitizer.h). Done here at the single submit choke point so every question type is covered
	// and a future entry widget can't bypass it. SurveyId/TrackingId are server-issued ids, not free text.
	FSurveyAnswers Sanitized = Answers;
	Sanitized.bComplete = true;
	for (FSurveyQuestionAnswer& Answer : Sanitized.Answers)
	{
		Answer.CommentText = SanitizeSurveyFreeText(Answer.CommentText);
	}

	// answered drives Polaris frequency capping; the answer payload goes to client analytics (Databricks).
	// The post-answer refresh is chained to the answered event SUCCEEDING (see SendAnsweredInteraction) -
	// refreshing before then would re-fetch the not-yet-capped survey and re-present it ("restart").
	SendAnsweredInteraction(Sanitized.TrackingId);
	if (AnalyticsSink.IsValid())
	{
		AnalyticsSink->RecordSurveyAnswers(Sanitized);
	}
}

bool FSurveyManager::IsSurveyActive() const
{
	return ActiveNotification.IsValid() || ActiveWindow.IsValid();
}

bool FSurveyManager::HandleRefreshTick(float /*DeltaTime*/)
{
	// Don't yank a survey the user is currently looking at / answering (spec: no re-call mid-survey).
	if (!IsSurveyActive())
	{
		FetchSurvey();
	}
	return true; // keep ticking
}

void FSurveyManager::HandleSurveyDismissed(const FSurveyAnswers& PartialAnswers)
{
	// The view interaction was already sent at present time. A dismissal sends NO answered event (it isn't
	// a completion, so it must not drive frequency capping) and does NOT suppress re-show.
	if (PartialAnswers.Answers.Num() == 0)
	{
		UE_LOGF(LogSurvey, Verbose, "Survey: dismissed with no answers (trackingId='%ls').", *PartialAnswers.TrackingId);
		return;
	}

	// Partial completion: emit whatever the user answered so far to analytics, flagged incomplete
	// (bComplete=false), so it can be distinguished from a finished survey downstream.
	FSurveyAnswers Partial = PartialAnswers;
	Partial.bComplete = false;
	for (FSurveyQuestionAnswer& Answer : Partial.Answers)
	{
		Answer.CommentText = SanitizeSurveyFreeText(Answer.CommentText);
	}
	if (AnalyticsSink.IsValid())
	{
		AnalyticsSink->RecordSurveyAnswers(Partial);
	}
	UE_LOGF(LogSurvey, Verbose, "Survey: dismissed after %d partial answer(s) (trackingId='%ls').",
		Partial.Answers.Num(), *Partial.TrackingId);
}

void FSurveyManager::CloseActiveSurface()
{
	if (ActiveNotification.IsValid())
	{
		ActiveNotification->ExpireAndFadeout();
		ActiveNotification.Reset();
	}
	if (ActiveWindow.IsValid())
	{
		ActiveWindow->RequestDestroyWindow();
		ActiveWindow.Reset();
	}
}

void FSurveyManager::SendViewInteraction(const FString& TrackingId)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	if (TrackingId.IsEmpty())
	{
		return;
	}

	const FString Now = UtcTimestampSeconds();
	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	Writer->WriteObjectStart();
	Writer->WriteObjectStart(TEXT("events")); // events are wrapped in an "events" object keyed by channel
	Writer->WriteArrayStart(TEXT("survey"));  // "survey" is the channel name
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("type"), TEXT("view"));
	Writer->WriteValue(TEXT("trackingId"), TrackingId);
	Writer->WriteValue(TEXT("count"), 1);
	Writer->WriteValue(TEXT("timestamp"), Now);
	Writer->WriteValue(TEXT("lastTimestamp"), Now);
	Writer->WriteObjectEnd();
	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd(); // events
	Writer->WriteObjectEnd();
	Writer->Close();

	PostInteraction(Body, MaxInteractionAttempts);
}

void FSurveyManager::SendAnsweredInteraction(const FString& TrackingId)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	if (TrackingId.IsEmpty())
	{
		return;
	}

	const FString Now = UtcTimestampSeconds();
	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	Writer->WriteObjectStart();
	Writer->WriteObjectStart(TEXT("events")); // events are wrapped in an "events" object keyed by channel
	Writer->WriteArrayStart(TEXT("survey"));  // "survey" is the channel name
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("type"), TEXT("action"));
	Writer->WriteValue(TEXT("trackingId"), TrackingId);
	Writer->WriteValue(TEXT("actionType"), TEXT("answered"));
	Writer->WriteValue(TEXT("timestamp"), Now);
	Writer->WriteObjectEnd();
	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd(); // events
	Writer->WriteObjectEnd();
	Writer->Close();

	// Refresh only once the answered event has actually been sent (spec), so the next /target reflects
	// the updated frequency-capping state instead of returning the just-answered survey again.
	TWeakPtr<FSurveyManager> WeakThis = AsWeak();
	PostInteraction(Body, MaxInteractionAttempts, [WeakThis]()
	{
		if (TSharedPtr<FSurveyManager> Pinned = WeakThis.Pin())
		{
			// Only re-fetch once nothing is on screen, so we never replace the thank-you screen
			// the user may still be reading.
			if (!Pinned->IsSurveyActive())
			{
				Pinned->FetchSurvey();
			}
		}
	});
}

void FSurveyManager::PostInteraction(const FString& Body, int32 AttemptsRemaining, TFunction<void()> OnSuccess)
{
	using namespace UE::Survey::FSurveyManagerHelpers::Private;

	const FString Token = TokenProvider.IsValid() ? TokenProvider->GetUserToken() : FString();
	if (Token.IsEmpty())
	{
		UE_LOGF(LogSurvey, Verbose, "Survey: No user token, skipping interaction event.");
		return;
	}

	const FString InteractionsUrl = GetSurveyInteractionsUrl(EndpointProvider.Get());
	if (InteractionsUrl.IsEmpty())
	{
		UE_LOGF(LogSurvey, Warning, "Survey: Couldn't resolve an /interactions endpoint, so the interaction event was dropped.");
		return;
	}

	TWeakPtr<FSurveyManager> WeakThis = AsWeak();

	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(InteractionsUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	Request->SetContentAsString(Body);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, Body, AttemptsRemaining, OnSuccess](FHttpRequestPtr, FHttpResponsePtr Response, bool bWasSuccessful)
		{
			const bool bOk = bWasSuccessful && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
			if (bOk)
			{
				if (OnSuccess)
				{
					OnSuccess();
				}
				return;
			}

			// Retry on transient failures (5xx / network) with exponential backoff; never block the UI.
			const bool bTransient = !bWasSuccessful || !Response.IsValid() || Response->GetResponseCode() >= HttpServerErrorThreshold;
			if (bTransient && AttemptsRemaining > 1)
			{
				const float Delay = FMath::Pow(2.0f, static_cast<float>(MaxInteractionAttempts - AttemptsRemaining));
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
					[WeakThis, Body, AttemptsRemaining, OnSuccess](float) -> bool
					{
						if (TSharedPtr<FSurveyManager> Pinned = WeakThis.Pin())
						{
							Pinned->PostInteraction(Body, AttemptsRemaining - 1, OnSuccess);
						}
						return false; // one-shot
					}), Delay);
			}
			else
			{
				const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
				const FString ResponseBody = Response.IsValid() ? Response->GetContentAsString() : FString();
				UE_LOGF(LogSurvey, Warning,
					"Survey: interaction event failed (HTTP %d, no more retries). Response: %ls",
					Code, *ResponseBody);
			}
		});
	Request->ProcessRequest();
}