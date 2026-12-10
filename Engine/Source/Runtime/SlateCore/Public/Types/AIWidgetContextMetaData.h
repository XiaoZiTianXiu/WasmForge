// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/ISlateMetaData.h"

/**
 * Interface a widget implements to contribute extra context to an AI Assistant query.
 *
 * Attach this to a widget when the visible text is not enough for the AI to answer well about the content
 * the widget represents. Use it to replace the question (GetQueryFormatOverride), steer how the AI answers
 * (GetQueryAdditionalInstructions), or add facts the AI cannot see such as an identifier (GetAdditionalContext).
 *
 * When the user queries the widget under the cursor, the Assistant walks the widget path and resolves
 * each value independently:
 * - GetQueryFormatOverride(): the visible query. Taken from the widget closest to the leaf
 *   that returns a non-empty value.
 * - GetQueryAdditionalInstructions(): hidden directions on how to answer. Taken from the
 *   widget closest to the leaf that returns a non-empty value, whether or not the query is overridden.
 * - GetAdditionalContext(): facts about the widget for the AI (data, not directions). Collected from
 *   every widget along the path, from root to leaf.
 *
 * Values are read at query time, so a subclass may compute them from live widget state.
 * For fixed text, attach FAIWidgetContextMetaData (below) and set its fields.
 */
class FAIWidgetContextMetaDataBase : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FAIWidgetContextMetaDataBase, ISlateMetaData)

	/**
	 * FText format used to build the user-visible query instead of the default one. The {NameToQuery}
	 * argument is replaced with the name or descriptor of what the user is asking about
	 * (e.g. "I would like to know what {NameToQuery} does."). Return empty to keep the default query.
	 */
	virtual FText GetQueryFormatOverride() const { return FText::GetEmpty(); }

	/** Hidden directions on how to answer, not shown in the UI. Applied independently of GetQueryFormatOverride(). */
	virtual FText GetQueryAdditionalInstructions() const { return FText::GetEmpty(); }

	/** Factual context about the widget for the AI, e.g. an identifier. Collected from every widget along the path. */
	virtual FString GetAdditionalContext() const { return FString(); }
};

/**
 * Fixed-text FAIWidgetContextMetaDataBase. Attach it to a widget and set the public fields to contribute
 * constant context.
 *
 * @code
 *	TSharedRef<FAIWidgetContextMetaData> Meta = MakeShared<FAIWidgetContextMetaData>();
 *	Meta->QueryFormatOverride = INVTEXT("I would like to know what '{NameToQuery}' means in the context of a crash report.");
 *	Meta->AdditionalContext = FString::Printf(TEXT("Selected element ID: %s"), *ID);
 *	MyWidget->AddMetadata(Meta);
 * @endcode
 */
class FAIWidgetContextMetaData : public FAIWidgetContextMetaDataBase
{
public:
	SLATE_METADATA_TYPE(FAIWidgetContextMetaData, FAIWidgetContextMetaDataBase)

	void Reset()
	{
		QueryFormatOverride = FText::GetEmpty();
		QueryAdditionalInstructions = FText::GetEmpty();
		AdditionalContext.Empty();
	}

	virtual FText GetQueryFormatOverride() const override { return QueryFormatOverride; }
	virtual FText GetQueryAdditionalInstructions() const override { return QueryAdditionalInstructions; }
	virtual FString GetAdditionalContext() const override { return AdditionalContext; }

	/** See FAIWidgetContextMetaDataBase::GetQueryFormatOverride(). */
	FText QueryFormatOverride;
	/** See FAIWidgetContextMetaDataBase::GetQueryAdditionalInstructions(). */
	FText QueryAdditionalInstructions;
	/** See FAIWidgetContextMetaDataBase::GetAdditionalContext(). */
	FString AdditionalContext;
};
