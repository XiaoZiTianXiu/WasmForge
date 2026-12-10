// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Experimental/ContentBrowserSearchOverride.h"
#include "Experimental/ContentBrowserSearchOverrideInternal.h"

namespace UE::Editor::ContentBrowser::Extension
{

// ---------------------------------------------------------------------------
// ICBSearchOverrideInstance
// ---------------------------------------------------------------------------

ICBSearchOverrideInstance::ICBSearchOverrideInstance() = default;
ICBSearchOverrideInstance::~ICBSearchOverrideInstance() = default;

bool ICBSearchOverrideInstance::IsOverrideActive() const
{
	return bIsOverrideActive;
}

void ICBSearchOverrideInstance::ToggleOverride()
{
	bIsOverrideActive = !bIsOverrideActive;
	GetInternalApi().OnOverrideActiveChanged.Broadcast();
}

void ICBSearchOverrideInstance::SetUserSearching(bool bIsSearching)
{
	GetInternalApi().OnRequestSetUserSearching.ExecuteIfBound(bIsSearching);
}

void ICBSearchOverrideInstance::RequestQuickFrontendListRefresh()
{
	GetInternalApi().OnRequestQuickFrontendListRefresh.ExecuteIfBound();
}

void ICBSearchOverrideInstance::PublishResults(TArrayView<TSharedPtr<FAssetViewItem>> Items)
{
	GetInternalApi().PublishedResults.Append(Items);
}

FInternalApiWrapper& ICBSearchOverrideInstance::GetInternalApi()
{
	if (!InternalApi)
	{
		InternalApi = MakeUnique<FInternalApiWrapper>(*this);
	}
	return *InternalApi;
}

void FInternalApiWrapper::OnFilteringReset()
{
	PublishedResults.Reset();
	bAllKnownItemsAvailableNotified = false;
	Instance.OnFilteringResetImplementation();
}

void FInternalApiWrapper::OnAllKnownItemsAvailable()
{
	if (!bAllKnownItemsAvailableNotified)
	{
		bAllKnownItemsAvailableNotified = true;
		Instance.OnAllKnownItemsAvailableImplementation();
	}
}

} // namespace UE::Editor::ContentBrowser::Extension
