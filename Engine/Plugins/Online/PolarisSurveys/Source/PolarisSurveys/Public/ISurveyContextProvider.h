// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h" // TFunction (EnsureTenureReady callback)

/**
 * Eligibility / localization parameters sent in the /target request body's `parameters` object.
 *
 * TRUST MODEL: for MVP these are CLIENT-SUPPLIED AND TRUSTED by Polaris. Several should instead be
 * derived/verified server-side in a future hardening pass, so a client can't game eligibility or
 * misreport consent - each such field is flagged "FUTURE: backend" below. Optional integer fields use
 * INDEX_NONE to mean "omit from the request".
 */
struct FSurveyTargetingParameters
{
	/** Required. Used by Polaris's language resolver for content localization (e.g. "en-US"). Client-derived from editor culture. */
	FString Language;

	/**
	 * Required. Consent flags (e.g. marketing, functional) so opted-out users are omitted.
	 * FUTURE: backend - source from the user's real consent (privacy/consent service), not a hardcoded client value.
	 */
	TArray<FString> AllowedContentTypes;

	/**
	 * Optional. ISO 3166-1 alpha-2 country code.
	 * FUTURE: backend - derive from the EG1 token / account service rather than trusting the client.
	 */
	FString Country;

	/** Optional. e.g. Windows, Mac, Linux. Client-derived OS name (no trust concern). */
	FString Platform;

	/**
	 * Optional. Number of editor sessions opened by this user. INDEX_NONE => omit.
	 * MVP: persisted client-side & trusted. FUTURE: backend if tenure must be tamper-resistant for eligibility.
	 */
	int32 SessionCount = INDEX_NONE;

	/**
	 * Optional. Days since first editor launch. INDEX_NONE => omit.
	 * MVP: persisted client-side & trusted. FUTURE: backend if tenure must be tamper-resistant for eligibility.
	 */
	int32 DaysSinceFirstUse = INDEX_NONE;

	/**
	 * Survey eligibility requires false. MVP: client-supplied and trusted.
	 * FUTURE: backend - derive from the EG1 internal_client claim server-side; it gates eligibility so it must not be client-trusted.
	 */
	bool bIsInternalEpicUser = false;
};

/**
 * Seam supplying the product tag and targeting parameters for a /target request. Distinguishes
 * which product's survey experience to query (Product.UE5 / Product.UEFN / Product.FAB / ...).
 * Swapped per product/platform; the manager depends only on this interface.
 */
class ISurveyContextProvider
{
public:
	virtual ~ISurveyContextProvider() = default;

	/** The product tag scoping the targeting request, e.g. "Product.UEFN". */
	virtual FString GetProductTag() const = 0;

	/** Current eligibility / localization parameters for this user/session. */
	virtual FSurveyTargetingParameters GetTargetingParameters() const = 0;

	/**
	 * Mark the start of an editor session. Implementations may use this to advance persisted
	 * tenure counters (e.g. sessionCount) and seed first-use tracking. Called once per session.
	 */
	virtual void RegisterSessionStart() {}

	/**
	 * Give any asynchronous targeting inputs a chance to finish before the first fetch, then invoke
	 * OnReady (exactly once, on the game thread). Default: ready immediately. Implementations that
	 * derive params from async sources (e.g. team-membership tenure) override this with a bounded wait.
	 */
	virtual void EnsureTenureReady(TFunction<void()> OnReady) { OnReady(); }
};
