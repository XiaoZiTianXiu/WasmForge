// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SurveyModel.h"

class SSurveyQuestion;

/** Builds the template widget for a model node. */
using FSurveyQuestionWidgetFactory = TFunction<TSharedRef<SSurveyQuestion>(const TSharedRef<FSurveyQuestion>&)>;

/**
 * Maps each question type to the factory that builds its template widget. A registry (TMap) rather
 * than a central switch, so new question types register a factory without touching dispatch code -
 * the extension point for the additional/reserved question types we'll add after the core works.
 */
class FSurveyQuestionWidgetFactoryRegistry
{
public:
	/** Process-wide registry, seeded with the built-in question types on first use. */
	static FSurveyQuestionWidgetFactoryRegistry& Get();

	/** Register (or override) the factory for a question type. */
	void RegisterFactory(ESurveyQuestionType Type, FSurveyQuestionWidgetFactory Factory);

	/** Build the template widget for a question, or null if its type has no registered factory. */
	TSharedPtr<SSurveyQuestion> Create(const TSharedRef<FSurveyQuestion>& Question) const;

private:
	FSurveyQuestionWidgetFactoryRegistry();

	TMap<ESurveyQuestionType, FSurveyQuestionWidgetFactory> Factories;
};
