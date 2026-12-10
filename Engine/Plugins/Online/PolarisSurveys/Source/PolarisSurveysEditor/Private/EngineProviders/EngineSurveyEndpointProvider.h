// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISurveyEndpointProvider.h"

/**
 * Default engine (UE editor) endpoint provider. The UE editor has no live PRM service lookup, so the core
 * resolves URLs from [SurveyService] config. Reports prod, so UE users only ever reach the prod host
 * (fail-closed). Developers target gamedev via the Survey.TargetUrl / Survey.InteractionsUrl overrides.
 * TODO: derive the environment from the token source once the UE token is known (Polaris EAS support).
 */
class FEngineSurveyEndpointProvider : public ISurveyEndpointProvider
{
public:
	virtual bool IsProdBackend() const override { return true; }
};