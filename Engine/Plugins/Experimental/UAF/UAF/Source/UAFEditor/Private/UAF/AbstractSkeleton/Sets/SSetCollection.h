// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AbstractSkeleton/Sets/SSetCollectionTreeView.h"
#include "Widgets/SCompoundWidget.h"

class SSearchBox;

namespace UE::UAF::Editor
{
	class SSetCollection : public SCompoundWidget, public FSelfRegisteringEditorUndoClient
	{
		SLATE_BEGIN_ARGS(SSetCollection) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonSetCollection> InSetCollection);
		virtual ~SSetCollection() override;

		void OnSetsChanged() const;
		
	private:
		TWeakObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
		TSharedPtr<SSetCollectionTreeView> TreeView;
		TSharedPtr<SSearchBox> SearchBox;

		FDelegateHandle OnSetsChangedHandle;
	};
}
