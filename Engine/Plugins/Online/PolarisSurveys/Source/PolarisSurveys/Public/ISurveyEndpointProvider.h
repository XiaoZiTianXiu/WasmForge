// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Seam for the host product's backend. The survey core keeps the cvar override, [SurveyService]
 * config, compiled dev fallback and the prod fail-closed rule; the host only answers two questions.
 */
class ISurveyEndpointProvider
{
public:
	virtual ~ISurveyEndpointProvider() = default;

	/** Base URL of the host's live PRM service, or empty if it has none. */
	virtual FString GetLiveServiceBaseUrl() const { return FString(); }

	/**
	 * True only when the editor's backend is POSITIVELY identified as prod.
	 * Must not mean "not dev" - unknown must return false. Used to pick the config
	 * environment and to block the dev-host fallback on prod.
	 */
	virtual bool IsProdBackend() const = 0;
};
