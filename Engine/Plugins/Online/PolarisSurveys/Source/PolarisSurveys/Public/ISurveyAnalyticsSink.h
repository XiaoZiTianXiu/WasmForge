// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSurveyAnswers;

/**
 * Seam for emitting collected survey answers to the client's analytics pipeline (ultimately
 * Databricks). Answers are never sent to Polaris. Each product/platform provides its own sink;
 * on the engine move the manager keeps depending on this interface and only the concrete sink swaps.
 */
class ISurveyAnalyticsSink
{
public:
	virtual ~ISurveyAnalyticsSink() = default;

	/** Record one completed survey's answers. Must be non-blocking and must not surface errors to the UI. */
	virtual void RecordSurveyAnswers(const FSurveyAnswers& Answers) = 0;
};

/**
 * Logs a structured summary of the answer payload (incl. SurveyId + TrackingId). Kept as an
 * offline/dev sink (e.g. when engine analytics is disabled); not the default.
 */
class FLoggingSurveyAnalyticsSink : public ISurveyAnalyticsSink
{
public:
	POLARISSURVEYS_API virtual void RecordSurveyAnswers(const FSurveyAnswers& Answers) override;
};

