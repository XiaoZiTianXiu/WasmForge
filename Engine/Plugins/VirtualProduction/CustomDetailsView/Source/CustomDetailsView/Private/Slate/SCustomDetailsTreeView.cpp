// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCustomDetailsTreeView.h"
#include "SCustomDetailsView.h"

namespace UE::CustomDetailsView::Private
{
	class FRegenerateItemsScope
	{
	public:
		FRegenerateItemsScope(TWeakPtr<SCustomDetailsView> InCustomDetailsViewWeak)
			: CustomDetailsViewWeak(InCustomDetailsViewWeak)
		{
		}
	
		~FRegenerateItemsScope()
		{
			if (TSharedPtr<SCustomDetailsView> CustomDetailsView = CustomDetailsViewWeak.Pin())
			{
				CustomDetailsView->OnTreeViewRegenerated();
			}
		}
	private:
		TWeakPtr<SCustomDetailsView> CustomDetailsViewWeak;
	};
}

void SCustomDetailsTreeView::SetCustomDetailsView(const TSharedRef<SCustomDetailsView>& InCustomDetailsView)
{
	CustomDetailsViewWeak = InCustomDetailsView;
}

STableViewBase::FReGenerateResults SCustomDetailsTreeView::ReGenerateItems(const FGeometry& MyGeometry)
{
	UE::CustomDetailsView::Private::FRegenerateItemsScope RegenerateItemsScope(CustomDetailsViewWeak);
	return STreeView<TSharedPtr<ICustomDetailsViewItem>>::ReGenerateItems(MyGeometry);
}
