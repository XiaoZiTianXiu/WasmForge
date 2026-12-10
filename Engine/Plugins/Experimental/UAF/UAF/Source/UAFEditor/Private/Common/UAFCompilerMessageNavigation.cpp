// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/UAFCompilerMessageNavigation.h"

#include "AnimNextRigVMAsset.h"
#include "EdGraphToken.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "IWorkspaceEditor.h"
#include "Logging/TokenizedMessage.h"
#include "RigVMModel/RigVMNode.h"
#include "RigVMModel/RigVMPin.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFNavigationToken.h"
#include "UncookedOnlyUtils.h"
#include "WorkspaceNavigation.h"

namespace UE::UAF::Editor
{

bool NavigateToMessageToken(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, const TSharedRef<IMessageToken>& InToken)
{
	switch(InToken->GetType())
	{
	case EMessageToken::EdGraph:
		{
			TSharedRef<FEdGraphToken> EdGraphToken = StaticCastSharedRef<FEdGraphToken>(InToken);

			// Token carries either the editor node directly, or (when the compiler couldn't resolve it) the model node.
			UObject* GraphObject = const_cast<UObject*>(EdGraphToken->GetGraphObject());
			URigVMEdGraphNode* EdGraphNode = Cast<URigVMEdGraphNode>(GraphObject);
			if(EdGraphNode == nullptr)
			{
				// An injected node (e.g. a variable getter on a host pin) has no editor node of its own - climb to the host node.
				for(URigVMNode* ModelNode = Cast<URigVMNode>(GraphObject); ModelNode && EdGraphNode == nullptr; ModelNode = ModelNode->GetTypedOuter<URigVMNode>())
				{
					EdGraphNode = UE::UAF::UncookedOnly::FUtils::FindEdNodeForModelNode(ModelNode);
				}
			}

			if(EdGraphNode)
			{
				UUAFRigVMAsset* Asset = EdGraphNode->GetTypedOuter<UUAFRigVMAsset>();
				if(Asset == nullptr)
				{
					return false;
				}

				FWorkspaceNavigationRequest Request;
				if(const UEdGraphPin* Pin = EdGraphToken->GetPin())
				{
					if(const URigVMPin* ModelPin = EdGraphNode->FindModelPinFromGraphPin(Pin))
					{
						Request.SetDetailsPropertyPath(ModelPin->GetSegmentPath(/*bIncludeRootPin*/true));
					}
				}

				InWorkspaceEditor->NavigateToObject(EdGraphNode, TInstancedStruct<FWorkspaceNavigationRequest>::Make(Request));

				return true;
			}
			break;
		}
	case EMessageToken::AssetName:
		{
			const TSharedRef<FUAFNavigationToken> NavigationToken = StaticCastSharedRef<FUAFNavigationToken>(InToken);
			if(UObject* Target = const_cast<UObject*>(NavigationToken->GetTarget()))
			{
				InWorkspaceEditor->NavigateToObject(Target, NavigationToken->GetRequest());

				return true;
			}
			break;
		}
	default:
		break;
	}

	return false;
}

}
