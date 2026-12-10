// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownFilterIdSuggestionFactory.h"

#include "Rundown/Factories/Filters/AvaRundownFactoriesUtils.h"
#include "SAssetSearchBox.h"

#define LOCTEXT_NAMESPACE "AvaRundownFilterIdSuggestionFactory"

namespace UE::AvaMediaEditor::Suggestion::Id::Private
{
	static const FName KeyName = FName(TEXT("ID"));
	static const FText CategoryLabel = LOCTEXT("IdCategoryLabel", "Ava-Rundown-Id");
	static const FString Suggestion = TEXT("Id");
	static const FText DisplayName = LOCTEXT("IdSuggestion","Id");
}

FName FAvaRundownFilterIdSuggestionFactory::GetSuggestionIdentifier() const
{
	using namespace UE::AvaMediaEditor::Suggestion::Id::Private;
	return KeyName;
}

void FAvaRundownFilterIdSuggestionFactory::AddSuggestion(const TSharedRef<FAvaRundownFilterSuggestionPayload>& InPayload)
{
	using namespace UE::AvaMediaEditor::Suggestion::Id::Private;

	const bool bIsFilterValueValid = InPayload->FilterValue.IsEmpty() || Suggestion.Contains(InPayload->FilterValue);
	if (bIsFilterValueValid && !InPayload->FilterCache.Contains(Suggestion))
	{
		InPayload->FilterCache.Add(Suggestion);
		InPayload->PossibleSuggestions.Add(FAssetSearchBoxSuggestion{Suggestion, DisplayName, CategoryLabel});
	}
}

bool FAvaRundownFilterIdSuggestionFactory::SupportSuggestionType(EAvaRundownSearchListType InSuggestionType) const
{
	return InSuggestionType != EAvaRundownSearchListType::None;
}

#undef LOCTEXT_NAMESPACE
