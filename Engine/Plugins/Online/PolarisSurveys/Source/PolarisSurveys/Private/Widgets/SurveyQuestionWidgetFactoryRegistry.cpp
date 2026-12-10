// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveyQuestionWidgetFactoryRegistry.h"

#include "SMultiSelectQuestion.h"
#include "SNPSScoreQuestion.h"
#include "SSurveyQuestion.h"

FSurveyQuestionWidgetFactoryRegistry& FSurveyQuestionWidgetFactoryRegistry::Get()
{
	static FSurveyQuestionWidgetFactoryRegistry Instance;
	return Instance;
}

FSurveyQuestionWidgetFactoryRegistry::FSurveyQuestionWidgetFactoryRegistry()
{
	// Built-in question types. Future types (OpenText/Ranking/...) register here too.
	RegisterFactory(ESurveyQuestionType::NPSScore, &SNPSScoreQuestion::Create);
	RegisterFactory(ESurveyQuestionType::MultiSelect, &SMultiSelectQuestion::Create);
	// Single-select is the multi-select widget in mutually-exclusive mode (see FMultiSelectQuestion::bSingleSelect).
	RegisterFactory(ESurveyQuestionType::SingleSelect, &SMultiSelectQuestion::Create);
}

void FSurveyQuestionWidgetFactoryRegistry::RegisterFactory(ESurveyQuestionType Type, FSurveyQuestionWidgetFactory Factory)
{
	Factories.Add(Type, MoveTemp(Factory));
}

TSharedPtr<SSurveyQuestion> FSurveyQuestionWidgetFactoryRegistry::Create(const TSharedRef<FSurveyQuestion>& Question) const
{
	if (const FSurveyQuestionWidgetFactory* Factory = Factories.Find(Question->Type))
	{
		return (*Factory)(Question);
	}
	// Unregistered/unknown type - caller skips this node gracefully.
	return nullptr;
}
