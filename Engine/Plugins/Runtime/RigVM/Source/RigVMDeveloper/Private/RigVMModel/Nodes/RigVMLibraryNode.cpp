// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/Nodes/RigVMFunctionEntryNode.h"
#include "RigVMModel/Nodes/RigVMFunctionReturnNode.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/Nodes/RigVMCollapseNode.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/RigVMFunctionLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMLibraryNode)

const TArray<URigVMNode*> URigVMLibraryNode::EmptyNodes;
const TArray<URigVMLink*> URigVMLibraryNode::EmptyLinks;


bool URigVMLibraryNode::IsDefinedAsConstant() const
{
	return !IsDefinedAsVarying();
}

bool URigVMLibraryNode::IsDefinedAsVarying() const
{
	if (URigVMGraph* Graph = GetContainedGraph())
	{
		const TArray<URigVMNode*>& Nodes = Graph->GetNodes();
		for(URigVMNode* Node : Nodes)
		{
			if (Node->IsDefinedAsVarying())
			{
				return true;
			}
		}
	}
	return false;
}

uint32 URigVMLibraryNode::GetStructureHash() const
{
	// Avoid hashing the template for library nodes
	return URigVMNode::GetStructureHash();
}

FText URigVMLibraryNode::GetToolTipText() const
{
	return FText::FromName(GetFunctionIdentifier().GetHostPackageName());
}

TArray<int32> URigVMLibraryNode::GetInstructionsForVMImpl(const FRigVMExtendedExecuteContext& Context, URigVM* InVM, const FRigVMASTProxy& InProxy) const
{
	TArray<int32> Instructions;

#if WITH_EDITOR

	if(InVM == nullptr)
	{
		return Instructions;
	}

	const FRigVMASTProxy Proxy = InProxy.GetChild((UObject*)this);
	for(URigVMNode* ContainedNode : GetContainedNodes())
	{
		Instructions.Append(ContainedNode->GetInstructionsForVM(Context, InVM, Proxy));
	}

#endif

	
	return Instructions;
}

/*
int32 URigVMLibraryNode::GetInstructionVisitedCount(URigVM* InVM, const FRigVMASTProxy& InProxy, bool bConsolidatePerNode) const
{
	int32 Count = 0;

#if WITH_EDITOR

	if(InVM == nullptr)
	{
		return Count;
	}

	const FRigVMASTProxy Proxy = InProxy.GetChild((UObject*)this);
	for(URigVMNode* ContainedNode : GetContainedNodes())
	{
		const int32 CountPerNode = ContainedNode->GetInstructionVisitedCount(InVM, Proxy, bConsolidatePerNode);
		Count += CountPerNode;
	}

#endif

	return Count;
}
*/

const TArray<URigVMNode*>& URigVMLibraryNode::GetContainedNodes() const
{
	if(URigVMGraph* Graph = GetContainedGraph())
	{
		return Graph->GetNodes();
	}
	return EmptyNodes;
}

const TArray<URigVMLink*>& URigVMLibraryNode::GetContainedLinks() const
{
	if (URigVMGraph* Graph = GetContainedGraph())
	{
		return Graph->GetLinks();
	}
	return EmptyLinks;

}

URigVMFunctionEntryNode* URigVMLibraryNode::GetEntryNode() const
{
	if (URigVMGraph* Graph = GetContainedGraph())
	{
		return Graph->GetEntryNode();
	}
	return nullptr;
}

URigVMFunctionReturnNode* URigVMLibraryNode::GetReturnNode() const
{
	if (URigVMGraph* Graph = GetContainedGraph())
	{
		return Graph->GetReturnNode();
	}
	return nullptr;
}

bool URigVMLibraryNode::Contains(URigVMLibraryNode* InContainedNode, bool bRecursive) const
{
	if(InContainedNode == nullptr)
	{
		return false;
	}
	
	for(URigVMNode* ContainedNode : GetContainedNodes())
	{
		if(ContainedNode == InContainedNode)
		{
			return true;
		}

		if(URigVMFunctionReferenceNode* FunctionReferenceNode = Cast<URigVMFunctionReferenceNode>(ContainedNode))
		{
			FRigVMGraphFunctionIdentifier ReferencedNode = FunctionReferenceNode->GetReferencedFunctionHeader().LibraryPointer;
			if(ReferencedNode.GetLibraryNodePath() == InContainedNode)
			{
				return true;
			}
		}
		if(URigVMLibraryNode* ContainedLibraryNode = Cast<URigVMLibraryNode>(ContainedNode))
		{
			if(ContainedLibraryNode->Contains(InContainedNode))
			{
				return true;
			}
		}
	}

	return false;
}

TArray<FRigVMExternalVariable> URigVMLibraryNode::GetExternalVariables() const
{
	TArray<FRigVMExternalVariable> Variables;

	if(URigVMGraph* ContainedGraph = GetContainedGraph())
	{
		TArray<FRigVMExternalVariable> ContainedVariables = ContainedGraph->GetExternalVariables();
		for(const FRigVMExternalVariable& ContainedVariable : ContainedVariables)
		{
			FRigVMExternalVariable::MergeExternalVariable(Variables, ContainedVariable);
		}
	}

	return Variables;
}

TMap<FRigVMGraphFunctionIdentifier, uint32> URigVMLibraryNode::GetDependencies() const
{
	TMap<FRigVMGraphFunctionIdentifier, uint32> Dependencies;
	
    TArray<URigVMNode*> NodesToProcess = GetContainedNodes();
    for (int32 i=0; i<NodesToProcess.Num(); ++i)
    {
    	const URigVMNode* Node = NodesToProcess[i];
    	if (const URigVMFunctionReferenceNode* RefNode = Cast<URigVMFunctionReferenceNode>(Node))
    	{
    		uint32 Hash = 0;
    		const FRigVMGraphFunctionData* FunctionData = RefNode->GetReferencedFunctionData();
    		if (FunctionData)
    		{
    			Hash = FunctionData->CompilationData.Hash;
    			for (const TPair<FRigVMGraphFunctionIdentifier, uint32>& Pair : FunctionData->Header.Dependencies)
    			{
    				Dependencies.Add(Pair);
    			}
    		}
    		Dependencies.Add(RefNode->GetReferencedFunctionHeader().LibraryPointer, Hash);
    	}
    	if (const URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Node))
    	{
    		NodesToProcess.Append(CollapseNode->GetContainedNodes());
    	}
    }
	
	return Dependencies;
}

FRigVMGraphFunctionIdentifier URigVMLibraryNode::GetFunctionIdentifier() const
{
	// Stamp the stored paths only, no identity Guid — a plain library node owns no function identity (subclasses override).
	FRigVMGraphFunctionIdentifier Identifier;
	FSoftObjectPath HostPath;
	if (URigVMFunctionLibrary* Library = GetLibrary())
	{
		HostPath = Library->GetFunctionHostObjectPath();
	}
	FRigVMGraphFunctionIdentifier::SetStoredPaths(Identifier, HostPath, this->GetPathName());
	return Identifier;
}

FGuid URigVMLibraryNode::GetArgumentGuidForPin(const URigVMPin* InPin) const
{
	// Base library nodes own no per-argument Guids; URigVMCollapseNode overrides this.
	return FGuid();
}

FRigVMGraphFunctionHeader URigVMLibraryNode::GetFunctionHeader(IRigVMGraphFunctionHost* InHostObject) const
{
	FRigVMGraphFunctionHeader Header;
	
	if (InHostObject == nullptr)
	{
		Header.LibraryPointer = GetFunctionIdentifier();
	}
	else
	{
		// Caller-supplied override host (asset-duplication / BuildData hydration that already resolved it).
		const FSoftObjectPath HostPath = FSoftObjectPath(Cast<UObject>(InHostObject));
		FRigVMGraphFunctionIdentifier::SetStoredPaths(Header.LibraryPointer, HostPath, this->GetPathName());

		// This branch bypasses GetFunctionIdentifier(), so stamp the raw owned Guid directly; routing through
		// CollapseNode->GetFunctionIdentifier() would derive a fallback keyed off the SOURCE host, not this override.
		if (const URigVMCollapseNode* CollapseNode = Cast<const URigVMCollapseNode>(this))
		{
			FRigVMGraphFunctionIdentifier::SetIdentityGuid(Header.LibraryPointer, CollapseNode->GetFunctionGuid());
		}
	}

	if (URigVMFunctionLibrary* Library = GetLibrary())
	{
		if (const FRigVMVariant* Variant = Library->GetFunctionVariant(GetFName()))
		{
			Header.Variant = *Variant;
		}
	}

	if (IRigVMGraphFunctionHost* Host = Header.LibraryPointer.ResolveHost(false))
	{
		if (FRigVMGraphFunctionData* Data = Host->GetRigVMGraphFunctionStore()->FindFunction(Header.LibraryPointer))
		{
			if (!Header.Variant.Guid.IsValid())
			{
				if (!Data->Header.Variant.Guid.IsValid())
				{
					Data->Header.Variant.Guid = FRigVMVariant::GenerateGUID();
				}
				Header.Variant = Data->Header.Variant;

				if (URigVMFunctionLibrary* Library = GetLibrary())
				{
					if (FRigVMVariant* Variant = Library->GetFunctionVariant(GetFName()))
					{
						Variant->Guid = Header.Variant.Guid;
					}
				}
			}
		}
	}

	if (!Header.Variant.Guid.IsValid())
	{
		Header.Variant.Guid = FRigVMVariant::GenerateGUID();
	}

    Header.Name = GetFName();
	Header.Description = GetNodeDescription();
    Header.Category = GetNodeCategory();
    Header.Keywords = GetNodeKeywords();
	
    Header.NodeColor = GetNodeColor();
	Header.NodeTitle = GetNodeTitle();
    for(URigVMPin* Pin : GetPins())
    {
    	FRigVMGraphFunctionArgument Arg;
    	Arg.Name = Pin->GetFName();
    	Arg.DisplayName = Pin->GetDisplayName();
    	Arg.bIsArray = Pin->IsArray();
    	Arg.Direction = Pin->GetDirection();
    	Arg.CPPType = *Pin->GetCPPType();
    	Arg.CPPTypeObject = Pin->GetCPPTypeObject();
    	Arg.DefaultValue = Pin->GetDefaultValue();
    	Arg.bIsConst = Pin->IsDefinedAsConstant();
    	Arg.bIsInputVariable = Pin->IsDefinedAsInputVariable();

    	// Export the per-argument Guid so reference nodes resolve by Guid across renames; invalid falls back to name matching.
    	Arg.Guid = GetArgumentGuidForPin(Pin);

    	TArray<URigVMPin*> PinsToProcess;
    	PinsToProcess.Add(Pin);
    	for (int32 i=0; i<PinsToProcess.Num(); ++i)
    	{
    		const FString SubPinPath = PinsToProcess[i]->GetSubPinPath(Pin, false);

    		const FText SubPinToolTip = GetToolTipTextForStructMember(PinsToProcess[i]);
    		if (!SubPinToolTip.IsEmpty())
    		{
    			Arg.PathToTooltip.Add(SubPinPath, SubPinToolTip);
    		}

    		PinsToProcess.Append(PinsToProcess[i]->GetSubPins());
    	}

    	Header.Arguments.Add(Arg);
    }

	// If the header already exists, try to find it and get its external variables, dependencies and layout.
	TArray<FString> Dependencies;
	TArray<FRigVMExternalVariable> ExternalVariables;
	if (IRigVMGraphFunctionHost* Host = Header.LibraryPointer.ResolveHost(false))
	{
		if (FRigVMGraphFunctionData* Data = Host->GetRigVMGraphFunctionStore()->FindFunction(Header.LibraryPointer))
		{
			Header.Dependencies = Data->Header.Dependencies;
			Header.ExternalVariables = Data->Header.ExternalVariables;
		}
		else
		{
			Header.ExternalVariables.Reset();
		}
	}

	Header.Layout = GetNodeLayout();
	
	return Header;
}

FRigVMVariant URigVMLibraryNode::GetFunctionVariant() const
{
	return GetFunctionHeader().Variant;
}

FRigVMVariantRef URigVMLibraryNode::GetFunctionVariantRef() const
{
	return FRigVMVariantRef(FSoftObjectPath(this), GetFunctionVariant());
}

TArray<FRigVMVariantRef> URigVMLibraryNode::GetMatchingVariants() const
{
	const FRigVMGraphFunctionHeader Header = GetFunctionHeader();
	if(Header.IsValid())
	{
		return Header.LibraryPointer.GetVariants(false);
	}
	return TArray<FRigVMVariantRef>();
}

bool URigVMLibraryNode::ContainsLocalVariable(const FName& InVariableName) const
{
	const URigVMGraph* ContainedGraph = GetContainedGraph();
	if (!ContainedGraph)
	{
		return false;
	}

	return ContainedGraph->LocalVariables.ContainsByPredicate(
		[InVariableName](const FRigVMGraphVariableDescription& LocalVariable) -> bool
		{
			return InVariableName == LocalVariable.Name;
		}
	);
}


