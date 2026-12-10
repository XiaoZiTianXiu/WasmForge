// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"
#include "UAF/AnimNodeCore/SUAFAnimNodeDescSelector.h"

class IAssetReferenceFilter;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::AnimNodeEditor
{
	class FModifierListController;

	class FUAFAnimNodeDescExDetails : public IPropertyTypeCustomization
	{
	public:
		static TSharedRef<IPropertyTypeCustomization> MakeInstance()
		{
			return MakeShareable(new FUAFAnimNodeDescExDetails());
		}

		static TSharedRef<IPropertyTypeCustomization> MakeInstance(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWeakWorkspaceEditor)
		{
			return MakeShareable(new FUAFAnimNodeDescExDetails(InWeakWorkspaceEditor));
		}

		// IPropertyTypeCustomization interface
		virtual void CustomizeHeader(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

	private:
		FUAFAnimNodeDescExDetails() = default;
		explicit FUAFAnimNodeDescExDetails(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak);
		void OnNodeDataChanged();

		/**
		 * What the header row's selector shows: the base node desc's type, the asset it carries, and whether every desc
		 * being edited agrees on both.
		 */
		FUAFAnimNodeDescSelection GetBaseNodeSelection() const;

		// Collapses the header row's selector when any base node desc being edited asks for its asset widget to be hidden
		EVisibility GetBaseNodeSelectorVisibility() const;

		// Set Node Desc from factory asset
		void SetBaseNodeFromAsset(UObject* Asset);

		// Replace the base node desc with a default constructed one of the given type
		void OnBaseNodeTypePicked(const UScriptStruct* InStruct);

		void OnClearBaseNode();

		TSharedPtr<IPropertyHandle> DataListHandle;
		TSharedPtr<IPropertyUtilities> CachedUtils;

		// Filters selectable/droppable assets to those legally referenceable from the owning asset
		TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter;

		// Owns the modifier list add/delete/reorder operations; kept alive for the lifetime of the panel
		TSharedPtr<FModifierListController> ModifierController;

		// The workspace editor hosting this details panel, if any.
		TWeakPtr<UE::Workspace::IWorkspaceEditor> WeakWorkspaceEditor;
	};
}
