// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISurveyAnalyticsSink.h"

/**
 * Default engine (UE editor) analytics sink: records a completed survey as one "Editor.PRM.SurveyResponse"
 * event through engine analytics (FEngineAnalytics). Same event and attribute shape as the UEFN sink so 
 * both products land in the same table, minus UEFN-specific project context. No-op when engine analytics is
 * unavailable or disabled (honors the editor's analytics opt-in).
 */
class FEngineSurveyAnalyticsSink : public ISurveyAnalyticsSink
{
public:
	virtual void RecordSurveyAnswers(const FSurveyAnswers& Answers) override;
};