// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomNodeBuilder.h"
#include "Module/RigVMTrait_UAFEventParameters.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class IDetailLayoutBuilder;
class URigVMController;
class URigVMNode;
namespace UE::UAF::Tests { struct FEventParametersLayoutTestAccess; }

namespace UE::UAF::Editor
{

// Details rows for the parameters of a User Defined Event, laid out like the Inputs of a function: a name, a type and a delete button per row.
// The parameters live in an FRigVMTrait_UAFEventParameters trait on the event node, which is added with the first parameter and removed with the last.
class UAFEDITOR_API FEventParametersLayout : public IDetailCustomNodeBuilder, public TSharedFromThis<FEventParametersLayout>
{
public:
	FEventParametersLayout(URigVMNode* InModelNode, URigVMController* InController);

	// True for nodes that can declare parameters
	static bool IsEventNode(const URigVMNode* InNode);

	// Adds the "Inputs" category for InModelNode to the details panel, with the add button in its header
	static void AddCategory(IDetailLayoutBuilder& InDetailBuilder, URigVMNode* InModelNode, URigVMController* InController);

private:
	friend struct UE::UAF::Tests::FEventParametersLayoutTestAccess;

	// IDetailCustomNodeBuilder interface
	virtual void SetOnRebuildChildren(FSimpleDelegate InOnRebuildChildren) override { OnRebuildChildren = InOnRebuildChildren; }
	virtual void GenerateHeaderRowContent(FDetailWidgetRow& NodeRow) override {}
	virtual void GenerateChildContent(IDetailChildrenBuilder& ChildrenBuilder) override;
	virtual bool RequiresTick() const override { return false; }
	virtual FName GetName() const override { return NAME_None; }
	virtual bool InitiallyCollapsed() const override { return false; }

	// Reads the parameters declared on the node. A node without the trait reads as an empty list.
	// False if the node is gone or the trait can't be read, in which case the declarations must not be written over
	bool ReadParameters(TArray<FUAFEventParameterInfo>& OutParameters) const;

	// Stores the parameters on the node, adding or removing the trait as needed
	void WriteParameters(const TArray<FUAFEventParameterInfo>& InParameters);

	void AddParameter();
	void RemoveParameter(int32 InParameterIndex);
	void RenameParameter(int32 InParameterIndex, FName InNewName);
	void ChangeParameterType(int32 InParameterIndex, const FAnimNextParamType& InNewType);

	// True if no other parameter than the one at InParameterIndex has this name
	bool IsNameAvailable(FName InName, int32 InParameterIndex) const;

	TWeakObjectPtr<URigVMNode> WeakModelNode;
	TWeakObjectPtr<URigVMController> WeakController;
	FSimpleDelegate OnRebuildChildren;
};

}
