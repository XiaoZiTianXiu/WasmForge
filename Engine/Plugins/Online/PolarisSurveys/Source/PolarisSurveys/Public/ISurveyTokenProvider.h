// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"

/** Broadcast when a user token first becomes available (e.g. on login complete). */
DECLARE_MULTICAST_DELEGATE(FOnSurveyTokenReady);

/**
 * Seam supplying the EG1 *user* bearer token used to authenticate /target and /interactions.
 *
 * Each host product supplies its own implementation (e.g. UEFN uses its own account sign-in)
 * The manager only ever depends on this interface.
 */
class ISurveyTokenProvider
{
public:
	virtual ~ISurveyTokenProvider() = default;
	
	/** Called once when the survey system starts (e.g. subscribe to login) */
	virtual void Initialize() {}

	/** Called when the survey system shuts down (e.g. unsubscribe). Safe if never initialized. */
	virtual void Shutdown() {}

	/** The current EG1 user access token, or empty if not logged in / unavailable. */
	virtual FString GetUserToken() const = 0;

	/** True when a usable token is available right now. */
	virtual bool IsTokenAvailable() const { return !GetUserToken().IsEmpty(); }

	/** Fires when the token becomes available (login complete), so the manager can fetch then. */
	virtual FOnSurveyTokenReady& OnTokenReady() = 0;
};
