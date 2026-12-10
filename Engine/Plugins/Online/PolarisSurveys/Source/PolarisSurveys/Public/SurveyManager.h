// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Interfaces/IHttpRequest.h"
#include "ISurveyContextProvider.h" // FSurveyTargetingParameters (by value in the inspect API)
#include "Templates/Function.h"     // TFunction (interaction success callback)
#include "Templates/SharedPointer.h"

struct FSurvey;
struct FSurveyAnswers;
class ISurveyTokenProvider; 
class ISurveyAnalyticsSink;
class ISurveyEndpointProvider;
class SNotificationItem;
class SWindow;

/**
 * The host product's implementations of the survey seams, handed to FSurveyManager::Initialize.
 * The manager only depends on these interfaces; each product (UEFN, UE etc.) supplies its own.
 * All four are required - Initialize disables the survey system if any is missing.
 */
struct FSurveyProviders
{
	TSharedPtr<ISurveyTokenProvider> Token;
	TSharedPtr<ISurveyContextProvider> Context;
	TSharedPtr<ISurveyAnalyticsSink> Analytics;
	TSharedPtr<ISurveyEndpointProvider> Endpoint;
};

/** Outcome of piping a raw /target body through the real present pipeline (for the dev query tool). */
enum class ESurveyPresentResult : uint8
{
	Presented,     // parsed and shown - view interaction dispatched fire-and-forget, client filter passed or bypassed
	NoSurvey,      // valid response but empty contentItems (nothing eligible)
	ParseFailed,   // body could not be parsed
	NotPresented   // parsed + eligible but not shown (no live UI, or surface creation failed) - no view event either way
};

/** Delegate carrying a raw /target response back to an inspector (dev tool), bypassing auto-present. */
DECLARE_DELEGATE_ThreeParams(FOnSurveyRawResponse, bool /*bSuccess*/, int32 /*HttpCode*/, const FString& /*Body*/);

/**
 * Where to present a survey. For MVP this is a CLIENT-SIDE decision (the real fetch path presents as
 * Toast; the dev test menu lets you pick Toast or Window).
 *
 * The spec's "locations" (toast / modal / slide-out) are optional channel metadata, orthogonal to
 * tags: tags answer WHICH survey, locations answer WHERE. The placement's location IS now parsed
 * (FSurvey::Locations) and SurfaceFromSurveyLocation() maps it to a surface, but PresentRawResponse still
 * hardcodes the surface to Toast (FORT-1121772) until all spec surfaces (modal/slide-out) are implemented.
 */
enum class ESurveySurface : uint8
{
	Toast,    // notification toast - the default / hardcoded MVP surface (backend location "toast")
	Window,   // standalone window - used for the backend "modal" location
	// Stubs for backend locations that don't have a dedicated surface yet. Until they're built,
	// PresentSurvey falls these back to the Toast presentation.
	SlideOut, // "slide-out": a panel that slides in from the edge (akin to the Ask-AI panel) - FUTURE
	Login     // "login": present on the login screen - FUTURE
};

/**
 * Orchestrates the Polaris survey lifecycle for the host editor: fetch via POST /target, present the
 * survey host, and emit interaction events (view/answered) and the answer payload to analytics.
 * Fortnite-specific glue (token + product context) is injected via seams, so the core flow lifts to an
 * engine plugin by swapping the provider implementations.
 */
class FSurveyManager : public TSharedFromThis<FSurveyManager>
{
public:
	POLARISSURVEYS_API static TSharedRef<FSurveyManager> Get();
	
	FSurveyManager();
	~FSurveyManager();

	/**
	 * Take the host's providers and subscribe to login so we fetch once a user token is available. No-op in a
	 * non-interactive process (commandlet / non-rendering), and disabled (with a warning) if any provider is missing.
	 */
	POLARISSURVEYS_API void Initialize(const FSurveyProviders& Providers);

	/** Unsubscribe and tear down. Safe to call repeatedly. */
	POLARISSURVEYS_API void UnInitialize();

	/**
	 * Call POST /target for this product and present the survey on success. No-op without a user token, in a
	 * non-interactive process (commandlet / non-rendering), or when no survey endpoint can be resolved.
	 */
	POLARISSURVEYS_API void FetchSurvey();

	/**
	 * Present a survey now (fetch path and the dev test menu's offline sample). Returns true if it was shown
	 * (a view interaction is then dispatched fire-and-forget), false if there's no live UI or surface creation failed.
	 */
	POLARISSURVEYS_API bool PresentSurvey(const TSharedRef<FSurvey>& Survey, ESurveySurface Surface);

	/**
	 * Dev/inspection: run the real POST /target with the given (possibly hand-edited) parameters and
	 * product tag, and hand the RAW response body back via the callback - no parsing, caching, or
	 * presenting. Lets a dev see exactly what the backend returns. The callback reports bSuccess=false
	 * synchronously when no user token is available or no endpoint can be resolved.
	 */
	POLARISSURVEYS_API void FetchSurveyForInspection(const FSurveyTargetingParameters& Params, const FString& ProductTag, FOnSurveyRawResponse OnResult);

	/**
	 * Dev/inspection: build a human-readable preview of the exact /target request WITHOUT sending it -
	 * the verb + URL, the headers we set (incl. the live Authorization bearer token), and the
	 * pretty-printed body. Lets a dev verify the whole request before querying, or copy it into curl. If no
	 * endpoint resolves, the URL line shows a placeholder, so the preview isn't a valid (copy-pastable) request.
	 */
	POLARISSURVEYS_API FString BuildInspectionRequestPreview(const FSurveyTargetingParameters& Params, const FString& ProductTag) const;

	/**
	 * Parse a raw /target body and, on success, run the full present pipeline: present as Toast (which
	 * dispatches the view interaction), then record the shown survey. Records into the cache only
	 * on Presented - other outcomes (see ESurveyPresentResult) leave any prior cache untouched.
	 */
	POLARISSURVEYS_API ESurveyPresentResult PresentRawResponse(const FString& ResponseBody);

	/**
	 * Accessor for the context provider so dev tools can prefill the current targeting parameters. Returns
	 * nullptr before Initialize(), or after an Initialize() that early-returned in a non-interactive process
	 * (see Initialize()). Callers must null-check.
	 */
	const ISurveyContextProvider* GetContextProvider() const { return ContextProvider.Get(); }

	/** True once a host has successfully initialized the survey system (with all providers). */
	bool IsInitialized() const { return bIsInitialized; }
	
private:
	void HandleTokenReady();
	void HandleTargetResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess);

	void HandleSurveyCompleted(const FSurveyAnswers& Answers);
	// Partial completion: the user dismissed early; record whatever they answered (flagged incomplete).
	void HandleSurveyDismissed(const FSurveyAnswers& PartialAnswers);
	void CloseActiveSurface();

	// Interaction events -> POST /interactions. Fire-and-forget, retried with backoff, never block UI.
	void SendViewInteraction(const FString& TrackingId);
	void SendAnsweredInteraction(const FString& TrackingId);
	// OnSuccess runs once the POST actually succeeds (after any retries). Used so the post-answer refresh
	// only happens once the answered event was sent (spec), not before.
	void PostInteraction(const FString& Body, int32 AttemptsRemaining, TFunction<void()> OnSuccess = TFunction<void()>());

	FString BuildTargetRequestBody(const FSurveyTargetingParameters& Params, const FString& ProductTag) const;

	/**
	 * Map a survey's placement location(s) to a presentation surface ("toast" -> Toast, "modal" -> Window,
	 * "slide-out" -> SlideOut, "login" -> Login), falling back to Toast when absent/unrecognized. Implemented but
	 * not yet called - PresentRawResponse still hardcodes Toast. Wire this in at FORT-1121772.
	 */
	ESurveySurface SurfaceFromSurveyLocation(const FSurvey& Survey) const;

	/** True while a survey surface is on screen - used to avoid re-fetching mid-survey. */
	bool IsSurveyActive() const;

	/** Periodic refresh tick (every CacheTtlMinutes); re-fetches unless a survey is currently shown. */
	bool HandleRefreshTick(float DeltaTime);

	bool bIsInitialized = false;

	TSharedPtr<ISurveyTokenProvider> TokenProvider; 
	TSharedPtr<ISurveyContextProvider> ContextProvider;
	TSharedPtr<ISurveyAnalyticsSink> AnalyticsSink;
	TSharedPtr<ISurveyEndpointProvider> EndpointProvider;
	FDelegateHandle TokenReadyHandle;
	
	// Unhooks on engine pre-exit, while Slate/ticker/other modules are still alive (not from the static destructor).
	FDelegateHandle EnginePreExitHandle;

	// Periodic /target refresh (spec: every 30 min, and after an answered event).
	FTSTicker::FDelegateHandle RefreshTickerHandle;

	// At most one survey is presented at a time (maxItems: 1 per product experience).
	TSharedPtr<SNotificationItem> ActiveNotification;
	TSharedPtr<SWindow> ActiveWindow;
};
