// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SBrowserFilters.h"

#include "Features/Browser/ViewModels/List/FilterSandboxViewModel.h"
#include "Internationalization/Text.h"
#include "Widgets/Input/SSearchBox.h"

#define LOCTEXT_NAMESPACE "SSandboxFilters"

namespace UE::SandboxedEditing
{
void SBrowserFilters::Construct(const FArguments& InArgs, const TSharedRef<FFilterSandboxViewModel>& InFilterSandboxViewModel)
{
	FilterSandboxViewModel = InFilterSandboxViewModel;
	
	ChildSlot
	[
		SNew(SSearchBox)
		.HintText(LOCTEXT("SearchHint", "Search sandboxes"))
		.OnTextChanged(this, &SBrowserFilters::OnSearchTextChanged)
		.OnTextCommitted(this, &SBrowserFilters::OnSearchTextCommitted)
		.DelayChangeNotificationsWhileTyping(true)
	];
}

void SBrowserFilters::OnSearchTextChanged(const FText& Text) const
{
	FilterSandboxViewModel->SetSearchText(Text);
}

void SBrowserFilters::OnSearchTextCommitted(const FText& InFilterText, ETextCommit::Type)
{
	if (!InFilterText.EqualTo(FilterSandboxViewModel->GetSearchText()))
	{
		OnSearchTextChanged(InFilterText);
	}
}
}

#undef LOCTEXT_NAMESPACE