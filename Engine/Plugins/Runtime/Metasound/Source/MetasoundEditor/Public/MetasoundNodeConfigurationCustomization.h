// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "InstancedStructDetails.h"

#define UE_API METASOUNDEDITOR_API

// Forward Declarations
struct FPropertyChangedEvent;
class FInstancedStructDataDetails;
class IDetailPropertyRow;
class IPropertyHandle;
class UMetasoundEditorGraphNode;

namespace Metasound::Editor
{
	class FMetaSoundNodeConfigurationCustomization : public FInstancedStructDataDetails
	{
	public:
		FMetaSoundNodeConfigurationCustomization(TSharedPtr<IPropertyHandle> InStructProperty, TWeakObjectPtr<UMetasoundEditorGraphNode> InNode)
			: FInstancedStructDataDetails(InStructProperty)
			, GraphNode(InNode)
		{
		}

		UE_API virtual void OnChildRowAdded(IDetailPropertyRow& ChildRow) override;

	protected:
		UE_API void OnChildPropertyChanged(const FPropertyChangedEvent& InPropertyChangedEvent);

		TWeakObjectPtr<UMetasoundEditorGraphNode> GraphNode;
	};
	
	using FMetaSoundNodeConfigurationDataDetails UE_DEPRECATED(5.8, "FMetaSoundNodeConfigurationDataDetails has been renamed. Use FMetaSoundNodeConfigurationCustomization instead") = FMetaSoundNodeConfigurationCustomization;
} // namespace Metasound::Editor

#undef UE_API
