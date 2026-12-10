// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNextFunctionReference.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"

namespace
{

struct FVisitedNode
{
	const void* Memory = nullptr;
	UE::UAF::UncookedOnly::FUAFBindingSite Site;
};

TArray<FVisitedNode> VisitNodes(const FInstancedStruct& InRoot, const UStruct* InMatchType)
{
	TArray<FVisitedNode> Nodes;
	UE::UAF::UncookedOnly::BindingPropertyUtils::Visit(InRoot, InMatchType,
		[&Nodes](const void* InNodeMemory, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
		{
			Nodes.Add({ InNodeMemory, InSite });
		});
	return Nodes;
}

// Returns the node visited at InMemory, or null when it was visited never or more than once.
const FVisitedNode* FindSingleNode(const TArray<FVisitedNode>& InNodes, const void* InMemory)
{
	const FVisitedNode* Found = nullptr;
	for (const FVisitedNode& Node : InNodes)
	{
		if (Node.Memory == InMemory)
		{
			if (Found != nullptr)
			{
				return nullptr;
			}
			Found = &Node;
		}
	}
	return Found;
}

bool ResolvesTo(FInstancedStruct& InRoot, const FVisitedNode& InNode, const FBindableValueBase* InBindable)
{
	return UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable(InRoot.GetMutableMemory(), InRoot.GetScriptStruct(), InNode.Site.PropertyPath) == InBindable;
}

bool HasBindingType(const FVisitedNode& InNode, EUAFBindingSourceType InType)
{
	const TOptional<EUAFBindingSourceType> BindingType = InNode.Site.GetBindingType();
	return BindingType.IsSet() && BindingType.GetValue() == InType;
}

FUAFPropertyBinding MakeFunctionBinding()
{
	FRigVMGraphFunctionHeader Header;
	Header.Name = TEXT("TestFunction");
	Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());

	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;
	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, nullptr));
	return Binding;
}

FUAFPropertyBinding MakeVariableBinding()
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Variable;
	return Binding;
}

bool IsMemberOf(const FVisitedNode& InNode, const UStruct* InOwnerStruct)
{
	const FProperty* Property = InNode.Site.GetProperty();
	return Property != nullptr && Property->GetOwnerStruct() == InOwnerStruct;
}

} // anonymous namespace

// The binding visitor walks reflected properties, including the Binding member of every bindable.
// Each node must be reported once. A bindable reports itself and its type, with a property path
// that resolves back to it.
TEST_CLASS(FBindableValueVisitorTests, "Animation.UAF.Functional")
{
	TEST_METHOD(BindingVisitor_ReportsNestedDescBindablesOnce)
	{
		TestCommandBuilder
			.Do(TEXT("Visit a blend desc whose Alpha and whose child's Alpha are both bound"), [&]()
			{
				using namespace UE::UAF;

				TInstancedStruct<FUAFAnimNodeDesc> Child;
				Child.InitializeAs<FUAFTwoWayBlendDesc>();
				Child.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetBinding(MakeVariableBinding());

				FInstancedStruct Root;
				Root.InitializeAs<FUAFTwoWayBlendDesc>();
				FUAFTwoWayBlendDesc& RootDesc = Root.GetMutable<FUAFTwoWayBlendDesc>();
				RootDesc.Alpha.SetBinding(MakeFunctionBinding());
				RootDesc.InputA.SetBase(Child);

				const FUAFTwoWayBlendDesc* ChildDesc = RootDesc.InputA.GetBase().GetPtr<FUAFTwoWayBlendDesc>();
				ASSERT_THAT(IsNotNull(ChildDesc));
				const FBindableFloat* Alphas[] = { &RootDesc.Alpha, &ChildDesc->Alpha };

				// Bindables: each once, reporting itself, its type and its binding, with a path that resolves to it
				const TArray<FVisitedNode> Bindables = VisitNodes(Root, FBindableValueBase::StaticStruct());
				for (const FVisitedNode& Node : Bindables)
				{
					ASSERT_THAT(IsNotNull(FindSingleNode(Bindables, Node.Memory)));
				}
				for (const FBindableFloat* Alpha : Alphas)
				{
					const FVisitedNode* Node = FindSingleNode(Bindables, Alpha);
					ASSERT_THAT(IsNotNull(Node));
					ASSERT_THAT(IsTrue(Node->Site.GetOwningBindable() == Alpha));
					ASSERT_THAT(IsTrue(Node->Site.GetBindableType() == FBindableFloat::StaticStruct()));
					ASSERT_THAT(IsTrue(HasBindingType(*Node, Alpha->GetBinding()->SourceType)));
					ASSERT_THAT(IsTrue(ResolvesTo(Root, *Node, Alpha)));
				}

				// Bindings: one per bound bindable
				const TArray<FVisitedNode> Bindings = VisitNodes(Root, FUAFPropertyBinding::StaticStruct());
				ASSERT_THAT(AreEqual(2, Bindings.Num()));
				for (const FBindableFloat* Alpha : Alphas)
				{
					ASSERT_THAT(IsNotNull(FindSingleNode(Bindings, Alpha->GetBinding())));
				}

				// Function calls: every binding holds one, reported once as a member of its binding
				const TArray<FVisitedNode> Calls = VisitNodes(Root, FUAFFunctionCall::StaticStruct());
				ASSERT_THAT(AreEqual(2, Calls.Num()));
				for (const FBindableFloat* Alpha : Alphas)
				{
					const FVisitedNode* Node = FindSingleNode(Calls, &Alpha->GetBinding()->FunctionCall);
					ASSERT_THAT(IsNotNull(Node));
					ASSERT_THAT(IsTrue(IsMemberOf(*Node, FUAFPropertyBinding::StaticStruct())));
				}

				// Function references: every call holds one, reported once as a member of its call
				const TArray<FVisitedNode> References = VisitNodes(Root, FAnimNextFunctionReference::StaticStruct());
				ASSERT_THAT(AreEqual(2, References.Num()));
				for (const FBindableFloat* Alpha : Alphas)
				{
					const FVisitedNode* Node = FindSingleNode(References, &Alpha->GetBinding()->FunctionCall.GetFunction());
					ASSERT_THAT(IsNotNull(Node));
					ASSERT_THAT(IsTrue(IsMemberOf(*Node, FUAFFunctionCall::StaticStruct())));
				}
			});
	}

	TEST_METHOD(BindingVisitor_ReportsRootBindableAndBindableInItsConstant)
	{
		TestCommandBuilder
			.Do(TEXT("Visit a bound FBindableStruct whose constant holds a bound bindable"), [&]()
			{
				using namespace UE::UAF;

				FInstancedStruct Constant;
				Constant.InitializeAs<FUAFTwoWayBlendDesc>();
				Constant.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetBinding(MakeVariableBinding());

				FInstancedStruct Root;
				Root.InitializeAs<FBindableStruct>();
				FBindableStruct& RootBindable = Root.GetMutable<FBindableStruct>();
				RootBindable.SetConstantValue(MoveTemp(Constant));
				RootBindable.SetBinding(MakeFunctionBinding());

				const FUAFTwoWayBlendDesc* ConstantDesc = RootBindable.GetConstantValue().GetPtr<FUAFTwoWayBlendDesc>();
				ASSERT_THAT(IsNotNull(ConstantDesc));
				const FBindableFloat& ConstantAlpha = ConstantDesc->Alpha;

				const TArray<FVisitedNode> Bindables = VisitNodes(Root, FBindableValueBase::StaticStruct());
				ASSERT_THAT(AreEqual(2, Bindables.Num()));

				// The root reports itself with an empty path
				const FVisitedNode* RootNode = FindSingleNode(Bindables, &RootBindable);
				ASSERT_THAT(IsNotNull(RootNode));
				ASSERT_THAT(IsTrue(RootNode->Site.GetOwningBindable() == &RootBindable));
				ASSERT_THAT(IsTrue(RootNode->Site.GetBindableType() == FBindableStruct::StaticStruct()));
				ASSERT_THAT(IsTrue(RootNode->Site.PropertyPath.IsEmpty()));

				// The bindable inside the root's instanced constant is found too
				const FVisitedNode* ConstantNode = FindSingleNode(Bindables, &ConstantAlpha);
				ASSERT_THAT(IsNotNull(ConstantNode));
				ASSERT_THAT(IsTrue(ConstantNode->Site.GetOwningBindable() == &ConstantAlpha));
				ASSERT_THAT(IsTrue(ConstantNode->Site.GetBindableType() == FBindableFloat::StaticStruct()));
				ASSERT_THAT(IsTrue(ResolvesTo(Root, *ConstantNode, &ConstantAlpha)));

				const TArray<FVisitedNode> Bindings = VisitNodes(Root, FUAFPropertyBinding::StaticStruct());
				ASSERT_THAT(AreEqual(2, Bindings.Num()));
				ASSERT_THAT(IsNotNull(FindSingleNode(Bindings, RootBindable.GetBinding())));
				ASSERT_THAT(IsNotNull(FindSingleNode(Bindings, ConstantAlpha.GetBinding())));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
