// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISurveyContextProvider.h"

/**
 * Default engine (UE editor) context provider: product tag Product.UE5 plus localization/platform and a
 * client-persisted tenure (session count, days since first use) that Polaris rule conditions can target.
 * Tenure is stored per OS user in EditorSettings.ini, so it is shared across all projects on the machine.
 */
class FEngineSurveyContextProvider : public ISurveyContextProvider
{
public:
	virtual FString GetProductTag() const override;
	virtual FSurveyTargetingParameters GetTargetingParameters() const override;
	virtual void RegisterSessionStart() override;

private:
	int32 GetSessionCount() const;
	int32 GetDaysSinceFirstUse() const;
};