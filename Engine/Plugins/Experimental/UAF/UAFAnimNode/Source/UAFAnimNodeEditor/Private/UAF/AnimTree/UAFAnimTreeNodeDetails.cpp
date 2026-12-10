// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/UAFAnimTreeNodeDetails.h"

#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "IDetailPropertyRow.h"
#include "InstancedStructDetails.h"
#include "Layout/Visibility.h"
#include "PropertyHandle.h"

namespace UE::UAF::AnimNodeEditor
{
	namespace Private
	{
		/**
		 *  subclass of InstancedStructDataDetails, which hides any Child Node Properties
		 */
		class FNodeDataDetails : public FInstancedStructDataDetails
		{
		public:
			explicit FNodeDataDetails(TSharedPtr<IPropertyHandle> InStructProperty)
				: FInstancedStructDataDetails(InStructProperty)
			{
			}

			virtual void OnChildRowAdded(IDetailPropertyRow& ChildRow) override
			{
				const TSharedPtr<IPropertyHandle> ChildHandle = ChildRow.GetPropertyHandle();
				if (!ChildHandle.IsValid())
				{
					return;
				}

				if (UncookedOnly::AnimTreeGraph::IsChildNodeEntryProperty(ChildHandle->GetProperty()))
				{
					// Authored as a pin connection instead.
					ChildRow.Visibility(EVisibility::Collapsed);
				}
			}
		};
	}

	TSharedRef<IDetailCustomization> FUAFAnimTreeNodeDetails::MakeInstance()
	{
		return MakeShared<FUAFAnimTreeNodeDetails>();
	}

	void FUAFAnimTreeNodeDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		const TSharedRef<IPropertyHandle> NodeDataHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUAFAnimTreeEdGraphNode, NodeData));
		DetailBuilder.HideProperty(NodeDataHandle);

		DetailBuilder.EditCategory(NodeDataHandle->GetDefaultCategoryName())
			.AddCustomBuilder(MakeShared<Private::FNodeDataDetails>(NodeDataHandle));
	}
}
