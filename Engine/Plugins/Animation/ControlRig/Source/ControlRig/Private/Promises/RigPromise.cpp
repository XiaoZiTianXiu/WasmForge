// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Promises/RigPromise.h"

#include "Rigs/RigHierarchy.h"

#if WITH_EDITORONLY_DATA
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"
#endif // WITH_EDITORONLY_DATA

namespace UE::ControlRig::Promises
{
	FGuid FindStaticElementPromiseID(const URigHierarchy& InHierarchy, const FRigElementKey& InElementKey)
	{
		const FName StoredPromiseID = InHierarchy.GetNameMetadata(InElementKey, GetPromiseIDMetadataName(), NAME_None);

		FGuid PromiseID;
		if (StoredPromiseID.IsNone() || !FGuid::Parse(StoredPromiseID.ToString(), PromiseID))
		{
			return FGuid();
		}

		return PromiseID;
	}
}

#if WITH_EDITORONLY_DATA
FRigPromiseNodePath::FRigPromiseNodePath(const TConstArrayView<TWeakObjectPtr<UObject>> InCallstack)
{
	Nodes.Reserve(InCallstack.Num());

	for (const TWeakObjectPtr<UObject>& Entry : InCallstack)
	{
		const URigVMNode* const Node = Cast<URigVMNode>(Entry.Get());
		if (!Node)
		{
			continue;
		}

		const URigVMGraph* const OwningGraph = Node->GetGraph();
		if (!OwningGraph || !OwningGraph->IsA<URigVMFunctionLibrary>())
		{
			Nodes.Emplace(Node);
		}
	}
}

const FSoftObjectPath& FRigPromiseNodePath::GetSpawnNode() const
{
	static const FSoftObjectPath NoSpawnNode;

	return Nodes.IsEmpty() ? NoSpawnNode : Nodes.Last();
}
#endif // WITH_EDITORONLY_DATA
