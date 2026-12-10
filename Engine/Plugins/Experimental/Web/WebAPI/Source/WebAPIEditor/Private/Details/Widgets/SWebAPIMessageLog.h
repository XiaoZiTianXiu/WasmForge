// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FWebAPIMessageLog;

class SWidget;

/** Lists WebAPI log entries. */
class WEBAPIEDITOR_API SWebAPIMessageLog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWebAPIMessageLog)
	{ }
	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, const TSharedRef<FWebAPIMessageLog>& InMessageLog);

private:
	/** Pointer to log widget */
	TSharedPtr<SWidget> LogListingWidget;

	TSharedPtr<FWebAPIMessageLog> MessageLog;
};
