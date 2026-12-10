// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::SandboxedEditing
{
class FFilterSandboxViewModel;

class SBrowserFilters : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SBrowserFilters) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FFilterSandboxViewModel>& InFilterSandboxViewModel);
	
private:
	
	/** Knows how to filter sandbox items. */
	TSharedPtr<FFilterSandboxViewModel> FilterSandboxViewModel;
	
	void OnSearchTextChanged(const FText& Text) const;
	void OnSearchTextCommitted(const FText& InFilterText, ETextCommit::Type Arg);
};
}

