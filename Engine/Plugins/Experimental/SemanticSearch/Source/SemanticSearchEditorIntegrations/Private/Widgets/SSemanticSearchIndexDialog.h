// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISemanticSearchModule.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"

class STextBlock;

namespace UE::SemanticSearch
{

class SSemanticSearchIndexDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSemanticSearchIndexDialog) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	~SSemanticSearchIndexDialog();

	/** Open the dialog as a standalone window. */
	static void Open();

private:
	void RefreshStats();
	void ShowThrobber();
	void OnIndexChanged(bool bSuccess);

	FSemanticSearchIndexStats CachedStats;
	TSharedPtr<SVerticalBox> StatsBox;
	TSharedPtr<SVerticalBox> ThrobberBox;
	TSharedPtr<STextBlock> StatusText;
	FDelegateHandle IndexChangedHandle;
};

} // namespace UE::SemanticSearch
