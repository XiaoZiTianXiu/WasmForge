// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintNodeReferences.h"

#include "BlueprintActionFilter.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintFieldNodeSpawner.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeSpawner.h"
#include "Algo/Find.h"
#include "BlueprintReferences/BlueprintEntryFamilies.h"
#include "BlueprintReferences/BlueprintPaletteIndex.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "InputCoreTypes.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_AddComponent.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_AssignDelegate.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_ClassDynamicCast.h"
#include "K2Node_ClearDelegate.h"
#include "K2Node_EventNodeInterface.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_Message.h"
#include "K2Node_RemoveDelegate.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_SwitchName.h"
#include "K2Node_SwitchString.h"
#include "K2Node_BaseAsyncTask.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EnumLiteral.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_GetClassDefaults.h"
#include "K2Node_GetNumEnumEntries.h"
#include "K2Node_GetSubsystem.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_PromotableOperator.h"
#include "K2Node_Select.h"
#include "K2Node_StructOperation.h"
#include "K2Node_Switch.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_Timeline.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/Subsystem.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::BlueprintReferences::Private
{
	UClass* WidgetAnimationEventClass()
	{
		static TWeakObjectPtr<UClass> Cached;
		if (!Cached.IsValid())
		{
			Cached = FindObject<UClass>(FTopLevelAssetPath(TEXT("/Script/UMGEditor"), TEXT("K2Node_WidgetAnimationEvent")));
		}
		return Cached.Get();
	}

	namespace
	{
		FName DeclaringTimeline()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddTimeline);
		}
		FName DeclaringComponent()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddComponentNode);
		}

		// Exact classes, so a subclass this table does not know never borrows its parent's verb. Entry rows say which subclasses are read through them.
		const FBuiltInNodeKind BuiltInKinds[] = {
			{ &UK2Node_Event::StaticClass, EBuiltInRole::Entry, EReferenceVerb::None, true, nullptr },
			{ &UK2Node_FunctionEntry::StaticClass, EBuiltInRole::Entry, EReferenceVerb::None, true, nullptr },
			{ &UK2Node_CustomEvent::StaticClass, EBuiltInRole::Entry, EReferenceVerb::None, false, nullptr },
			{ &UK2Node_ComponentBoundEvent::StaticClass, EBuiltInRole::Entry, EReferenceVerb::None, false, nullptr },
			{ &WidgetAnimationEventClass, EBuiltInRole::Entry, EReferenceVerb::None, false, nullptr },
			{ &UK2Node_Timeline::StaticClass, EBuiltInRole::Anchor, EReferenceVerb::None, false, &DeclaringTimeline },
			{ &UK2Node_AddComponent::StaticClass, EBuiltInRole::Anchor, EReferenceVerb::None, false, &DeclaringComponent },
			{ &UK2Node_AddDelegate::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Add, false, nullptr },
			// The assign node prints "add" and creates back as a plain add node.
			{ &UK2Node_AssignDelegate::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Add, false, nullptr },
			{ &UK2Node_RemoveDelegate::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Remove, false, nullptr },
			{ &UK2Node_ClearDelegate::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Clear, false, nullptr },
			{ &UK2Node_VariableSet::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Set, false, nullptr },
			{ &UK2Node_Message::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Message, false, nullptr },
			{ &UK2Node_MakeStruct::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Make, false, nullptr },
			{ &UK2Node_BreakStruct::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Break, false, nullptr },
			{ &UK2Node_SetFieldsInStruct::StaticClass, EBuiltInRole::Plain, EReferenceVerb::SetMembers, false, nullptr },
			{ &UK2Node_DynamicCast::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Cast, false, nullptr },
			{ &UK2Node_CastByteToEnum::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Cast, false, nullptr },
			{ &UK2Node_ClassDynamicCast::StaticClass, EBuiltInRole::Plain, EReferenceVerb::CastClass, false, nullptr },
			{ &UK2Node_EnumLiteral::StaticClass, EBuiltInRole::Plain, EReferenceVerb::EnumLiteral, false, nullptr },
			{ &UK2Node_GetNumEnumEntries::StaticClass, EBuiltInRole::Plain, EReferenceVerb::EnumCount, false, nullptr },
			{ &UK2Node_ForEachElementInEnum::StaticClass, EBuiltInRole::Plain, EReferenceVerb::ForEach, false, nullptr },
			{ &UK2Node_GetClassDefaults::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Defaults, false, nullptr },
			// The subsystem getters share one verb; the subsystem class's own base picks the node class.
			{ &UK2Node_GetSubsystem::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Subsystem, false, nullptr },
			{ &UK2Node_GetEngineSubsystem::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Subsystem, false, nullptr },
			{ &UK2Node_GetEditorSubsystem::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Subsystem, false, nullptr },
			{ &UK2Node_GetSubsystemFromPC::StaticClass, EBuiltInRole::Plain, EReferenceVerb::PcSubsystem, false, nullptr },
			{ &UK2Node_Select::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Select, false, nullptr },
			// Switch classes in other modules are told apart by the type they switch on (SwitchClassesBySpelling).
			{ &UK2Node_SwitchEnum::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Switch, false, nullptr },
			{ &UK2Node_SwitchInteger::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Switch, false, nullptr },
			{ &UK2Node_SwitchString::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Switch, false, nullptr },
			{ &UK2Node_SwitchName::StaticClass, EBuiltInRole::Plain, EReferenceVerb::Switch, false, nullptr },
		};

		FString FieldSpawnerSpelling(const UBlueprintNodeSpawner& Spawner)
		{
			const UBlueprintFieldNodeSpawner* FieldSpawner = Cast<UBlueprintFieldNodeSpawner>(&Spawner);
			const UObject* Field = FieldSpawner ? FieldSpawner->GetField().ToUObject() : nullptr;
			return Field ? GetTypeReference(*Field) : FString();
		}

		FString CastTargetSpelling(const UK2Node_DynamicCast* CastNode)
		{
			const UClass* TargetType = CastNode ? CastNode->TargetType.Get() : nullptr;
			return TargetType ? GetTypeReference(*TargetType->GetAuthoritativeClass()) : FString();
		}

		const FTypeRefRow TypeRefRows[] = {
			{ &UK2Node_StructOperation::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UK2Node_StructOperation& StructOperation = static_cast<const UK2Node_StructOperation&>(Node);
					return StructOperation.StructType && VerbForNodeClass(*Node.GetClass()) != EReferenceVerb::None
						? GetTypeReference(*StructOperation.StructType) : FString();
				},
				&FieldSpawnerSpelling },
			{ &UK2Node_DynamicCast::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					return CastTargetSpelling(static_cast<const UK2Node_DynamicCast*>(&Node));
				},
				[](const UBlueprintNodeSpawner& Spawner) -> FString
				{
					return CastTargetSpelling(Cast<UK2Node_DynamicCast>(Spawner.GetTemplateNode()));
				} },
			{ &UK2Node_SwitchEnum::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UEnum* Enum = static_cast<const UK2Node_SwitchEnum&>(Node).GetEnum();
					return Enum ? GetTypeReference(*Enum) : FString();
				},
				&FieldSpawnerSpelling },
			// Typed switches spell their selection type while it is unique to one class; empty keeps the palette path.
			{ &UK2Node_Switch::StaticClass,
				[](const UEdGraphNode& Node) { return SwitchTypeSpelling(&Node); },
				[](const UBlueprintNodeSpawner& Spawner) { return SwitchTypeSpelling(Spawner.GetTemplateNode()); } },
			// Only the safe cast has a spelling; the unsafe one is a compiler intermediate and takes the marker.
			{ &UK2Node_CastByteToEnum::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UK2Node_CastByteToEnum& ByteCast = static_cast<const UK2Node_CastByteToEnum&>(Node);
					return ByteCast.Enum && ByteCast.bSafe ? GetTypeReference(*ByteCast.Enum) : FString();
				},
				nullptr },
			{ &UK2Node_EnumLiteral::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UEnum* Enum = static_cast<const UK2Node_EnumLiteral&>(Node).Enum;
					return Enum ? GetTypeReference(*Enum) : FString();
				},
				nullptr },
			{ &UK2Node_GetNumEnumEntries::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UEnum* Enum = static_cast<const UK2Node_GetNumEnumEntries&>(Node).Enum;
					return Enum ? GetTypeReference(*Enum) : FString();
				},
				nullptr },
			{ &UK2Node_ForEachElementInEnum::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UEnum* Enum = static_cast<const UK2Node_ForEachElementInEnum&>(Node).Enum;
					return Enum ? GetTypeReference(*Enum) : FString();
				},
				nullptr },
			// A configured getter has no class pin, so the class typing its result pin is the identity.
			{ &UK2Node_GetSubsystem::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					// GetResultPin asserts on a node whose pins were never allocated.
					const UEdGraphPin* Result = Node.FindPin(UEdGraphSchema_K2::PN_ReturnValue)
						? static_cast<const UK2Node_GetSubsystem&>(Node).GetResultPin() : nullptr;
					const UClass* Class = Result ? Cast<UClass>(Result->PinType.PinSubCategoryObject.Get()) : nullptr;
					return Class && Class != USubsystem::StaticClass()
						? GetTypeReference(*Class->GetAuthoritativeClass()) : FString();
				},
				nullptr },
			{ &UK2Node_GetClassDefaults::StaticClass,
				[](const UEdGraphNode& Node) -> FString
				{
					const UClass* InputClass = static_cast<const UK2Node_GetClassDefaults&>(Node).GetInputClass();
					return InputClass ? GetTypeReference(*InputClass->GetAuthoritativeClass()) : FString();
				},
				nullptr },
		};

		FString TypeRefReferenceForNode(const FTypeRefRow& Row, const UEdGraphNode& Node)
		{
			const FString Body = Row.FromNode(Node);
			if (Body.IsEmpty())
			{
				return Body;
			}
			const EReferenceVerb Verb = VerbForNodeClass(*Node.GetClass());
			return Verb == EReferenceVerb::None ? FString() : MakeReference(Verb, Body);
		}

		TOptional<TMap<FString, TArray<UClass*>>> SwitchClassCache;
		TMap<FObjectKey, TWeakObjectPtr<UClass>> CreationClassCache;

		// The reference body of a variable node: "self.Name", "local.Name" or "Owner.Name".
		FString VariableBody(const UK2Node_Variable& VariableNode, const UBlueprint& Blueprint)
		{
			const FProperty* Property = VariableNode.GetPropertyForVariable();
			const FString Name = Property ? MemberSpelling(*Property) : VariableNode.GetVarName().ToString();
			if (VariableNode.VariableReference.IsLocalScope())
			{
				return FString(LocalOwner) + MemberSeparator + Name;
			}
			if (VariableNode.VariableReference.IsSelfContext())
			{
				return FString(SelfOwner) + MemberSeparator + Name;
			}
			// A member of a class that does not resolve is nothing to spell; reading it as self could bind to a same-named variable of this Blueprint.
			const UClass* SourceClass = VariableNode.GetVariableSourceClass();
			return SourceClass ? MemberOwnerSpelling(*SourceClass, &Blueprint, /*bSelfContext*/ false) + MemberSeparator + Name : FString();
		}

		bool IsEntryPointNode(const UEdGraphNode& Node)
		{
			return IsBuiltInEntryClass(*Node.GetClass()) || Node.GetClass()->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass());
		}

		// What a function graph's entry node implements: the inherited declaration it overrides, else the Blueprint's own function.
		FString FunctionEntryIdentity(const UK2Node_FunctionEntry& EntryNode, UBlueprint& Blueprint)
		{
			const UEdGraph* Graph = EntryNode.GetGraph();
			// A dispatcher's signature graph declares the delegate; its entry node is not somewhere execution enters.
			if (!Graph || Blueprint.DelegateSignatureGraphs.Contains(Graph))
			{
				return FString();
			}
			UFunction* Declaration = nullptr;
			FBlueprintEditorUtils::GetOverrideFunctionClass(&Blueprint, Graph->GetFName(), &Declaration);
			while (Declaration && Declaration->GetSuperFunction())
			{
				Declaration = Declaration->GetSuperFunction();
			}
			const UClass* Owner = Declaration ? Declaration->GetOwnerClass() : nullptr;
			if (!Owner || Owner->ClassGeneratedBy == &Blueprint)
			{
				return FString(SelfOwner) + MemberSeparator + Graph->GetName();
			}
			return MemberReferenceText(*Owner, MemberSpelling(*Declaration), &Blueprint);
		}

		// Creation builds a dispatcher handler as a custom event with the dispatcher's parameters as output pins and keeps no link to it, so an
		// event whose pins are a dispatcher's parameters reads back as that dispatcher's handler, unless creation would refuse a handler of it
		// on this Blueprint (an inherited private dispatcher), which leaves a plain custom event. When several match, the first wins: the
		// Blueprint's own class before its parents, each in declaration order. A custom event without pins is a plain custom event, which
		// creation rebuilds as it is.
		FString DispatcherHandlerIdentity(const UK2Node_CustomEvent& CustomEvent, const UBlueprint& Blueprint)
		{
			const UClass* Scope = Blueprint.SkeletonGeneratedClass ? Blueprint.SkeletonGeneratedClass.Get() : Blueprint.GeneratedClass.Get();
			if (!Scope || CustomEvent.GetClass() != UK2Node_CustomEvent::StaticClass() || CustomEvent.UserDefinedPins.IsEmpty())
			{
				return FString();
			}
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			const FMulticastDelegateProperty* Match = nullptr;
			for (TFieldIterator<FMulticastDelegateProperty> It(Scope); It; ++It)
			{
				const UFunction* Signature = It->SignatureFunction.Get();
				if (!Signature || !MemberOperationRefusal(**It, *Scope, EReferenceVerb::Add, Blueprint).IsEmpty())
				{
					continue;
				}
				// The parameters UK2Node_CustomEvent::CreateFromFunction turns into pins.
				int32 PinIndex = 0;
				bool bMatches = true;
				for (TFieldIterator<FProperty> ParamIt(Signature); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm) && bMatches; ++ParamIt)
				{
					if (ParamIt->HasAnyPropertyFlags(CPF_OutParm) && !ParamIt->HasAnyPropertyFlags(CPF_ReferenceParm))
					{
						continue;
					}
					FEdGraphPinType PinType;
					Schema->ConvertPropertyToPinType(*ParamIt, PinType);
					const TSharedPtr<FUserPinInfo>* Pin = CustomEvent.UserDefinedPins.IsValidIndex(PinIndex) ? &CustomEvent.UserDefinedPins[PinIndex] : nullptr;
					bMatches = Pin && (*Pin)->PinName == ParamIt->GetFName() && (*Pin)->DesiredPinDirection == EGPD_Output && (*Pin)->PinType == PinType;
					++PinIndex;
				}
				if (!bMatches || PinIndex != CustomEvent.UserDefinedPins.Num())
				{
					continue;
				}
				Match = *It;
				break;
			}
			if (!Match || !Match->GetOwnerClass())
			{
				return FString();
			}
			return SignatureEventPrefix + MemberReferenceText(*Match->GetOwnerClass(), MemberSpelling(*Match), &Blueprint) + PartSeparator + CustomEvent.CustomFunctionName.ToString();
		}

		// The text after "entry " for an entry point node; empty when the node has no spelling, such as a broken binding.
		FString EntryIdentityForNode(const UEdGraphNode& Node, UBlueprint& Blueprint)
		{
			if (const UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(&Node))
			{
				const FString HandlerIdentity = DispatcherHandlerIdentity(*CustomEvent, Blueprint);
				return HandlerIdentity.IsEmpty() ? CustomEventPrefix + CustomEvent->CustomFunctionName.ToString() : HandlerIdentity;
			}
			if (FindEntryFamilyForClass(Node.GetClass()) || DeclaresUnusableFamily(*Node.GetClass()))
			{
				return FamilyIdentityForNode(Node);
			}
			if (const UK2Node_ComponentBoundEvent* BoundEventNode = Cast<UK2Node_ComponentBoundEvent>(&Node))
			{
				// A broken binding no longer names real members.
				const UClass* SelfClass = Blueprint.SkeletonGeneratedClass ? Blueprint.SkeletonGeneratedClass.Get() : Blueprint.GeneratedClass.Get();
				if (BoundEventNode->GetTargetDelegateProperty() && SelfClass
					&& FindFProperty<FObjectProperty>(SelfClass, BoundEventNode->ComponentPropertyName))
				{
					return FString(SelfOwner) + MemberSeparator + BoundEventNode->ComponentPropertyName.ToString() + MemberSeparator
						+ BoundEventNode->DelegatePropertyName.ToString();
				}
				return FString();
			}
			if (Node.GetClass() == WidgetAnimationEventClass())
			{
				// A binding to an animation the Blueprint no longer has names nothing; the compiled binding would not find it either.
				FWidgetAnimationEventFields Fields;
				const UClass* SelfClass = BlueprintSelfScope(Blueprint);
				return ReadWidgetAnimationEventFields(Node, Fields) && SelfClass && FindFProperty<FObjectProperty>(SelfClass, Fields.Animation)
					? MakeWidgetAnimationEventIdentity(Fields) : FString();
			}
			if (const UK2Node_Event* EventNode = Node.IsA<UK2Node_ActorBoundEvent>() ? nullptr : Cast<UK2Node_Event>(&Node))
			{
				const UFunction* Signature = EventNode->FindEventSignatureFunction();
				if (Signature && Signature->GetOwnerClass())
				{
					const FString Spelling = MemberReferenceText(*Signature->GetOwnerClass(), MemberSpelling(*Signature), &Blueprint);
					// A handler keeps its own function name while its pins come from the referenced function.
					const FName OwnName = EventNode->CustomFunctionName;
					if (!OwnName.IsNone() && OwnName != Signature->GetFName())
					{
						// Creation makes a plain event node unless the registry has a handler spawner for this class, signature and name, so any other node
						// would not come back as itself. The lookup is read-only: reading a reference never registers actions or touches a package.
						const bool bPlain = Node.GetClass() == UK2Node_Event::StaticClass();
						// A plain event would come back as another class where a registration of that class matches its signature and name.
						if (bPlain ? HasHandlerSpawner(nullptr, *Signature, OwnName) : !HasHandlerSpawner(Node.GetClass(), *Signature, OwnName))
						{
							return FString();
						}
						return SignatureEventPrefix + Spelling + PartSeparator + OwnName.ToString();
					}
					return Node.GetClass() == UK2Node_Event::StaticClass() ? Spelling : FString();
				}
				return FString();
			}
			if (const UK2Node_FunctionEntry* EntryNode = Cast<UK2Node_FunctionEntry>(&Node))
			{
				return FunctionEntryIdentity(*EntryNode, Blueprint);
			}
			return FString();
		}

		// A reference for the node kinds whose identity is a member, a macro, an event or a type.
		FString MemberKindReference(const UEdGraphNode& Node, const UBlueprint& Blueprint)
		{
			if (const UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(&Node))
			{
				const UFunction* Function = CallNode->GetTargetFunction();
				// Creation picks the node class from the function, so a call node of another class (a legacy operator, an input getter) would come back as a different node.
				const bool bPlainCall = !Node.IsA<UK2Node_CallParentFunction>() && VerbForNodeClass(*Node.GetClass()) != EReferenceVerb::Message;
				if (Function && bPlainCall && Node.GetClass() != CreationNodeClassForFunction(*Function))
				{
					return FString();
				}
				if (Function && Function->GetOwnerClass())
				{
					// A parent call names the nearest ancestor implementation.
					const FString Body = Node.IsA<UK2Node_CallParentFunction>()
						? FString(ParentOwner) + MemberSeparator + MemberSpelling(*Function)
						: MemberReferenceText(*Function->GetOwnerClass(), MemberSpelling(*Function), &Blueprint);
					return MakeReference(VerbForNodeClass(*Node.GetClass()), Body);
				}
				return FString();
			}
			if (IsMemberDelegateNodeClass(*Node.GetClass()))
			{
				// The editor builds every dispatcher node with a target pin, so the node's context says nothing about the owner.
				const FProperty* Property = CastChecked<UK2Node_BaseMCDelegate>(&Node)->GetProperty();
				if (Property && Property->GetOwnerClass())
				{
					return MakeReference(VerbForNodeClass(*Node.GetClass()),
						MemberReferenceText(*Property->GetOwnerClass(), MemberSpelling(*Property), &Blueprint));
				}
				return FString();
			}
			if (const UK2Node_MacroInstance* MacroNode = Cast<UK2Node_MacroInstance>(&Node))
			{
				const UEdGraph* MacroGraph = MacroNode->GetMacroGraph();
				return MacroGraph ? MacroReference(*MacroGraph, &Blueprint) : FString();
			}
			if (const UK2Node_BaseAsyncTask* AsyncNode = Cast<UK2Node_BaseAsyncTask>(&Node))
			{
				// An async node's identity is its factory function. It spells a reference only when the registry
				// binds that factory to this exact node class and to no other, so creation reproduces the same
				// node; the reference cannot carry the class.
				const UFunction* Factory = AsyncNode->GetFactoryFunction();
				if (Factory && Factory->GetOwnerClass() && FactorySpawnerCount(Factory) == 1
					&& FindFactorySpawner(Factory, Node.GetClass()))
				{
					return MemberReferenceText(*Factory->GetOwnerClass(), MemberSpelling(*Factory), &Blueprint);
				}
				return FString();
			}
			if (const FTypeRefRow* Row = TypeRefRowFor(Node.GetClass()))
			{
				return TypeRefReferenceForNode(*Row, Node);
			}
			return FString();
		}
	}

	const FTypeRefRow* TypeRefRowFor(const UClass* NodeClass)
	{
		for (const FTypeRefRow& Row : TypeRefRows)
		{
			if (NodeClass && NodeClass->IsChildOf(Row.NodeClass()))
			{
				return &Row;
			}
		}
		return nullptr;
	}

	FString TypeRefReferenceForSpawner(const FTypeRefRow& Row, const UBlueprintNodeSpawner& Spawner)
	{
		if (!Row.FromSpawner || !Spawner.NodeClass)
		{
			return FString();
		}
		const EReferenceVerb Verb = VerbForNodeClass(*Spawner.NodeClass.Get());
		// Rows read the spawner's template node.
		const FTemplateCacheScope TemplateScope;
		const FString Body = Row.FromSpawner(Spawner);
		return Body.IsEmpty() || Verb == EReferenceVerb::None ? FString() : MakeReference(Verb, Body);
	}

	bool CanBlueprintOwnEvent(const UBlueprint& Blueprint, const UClass& Owner)
	{
		if (OwnerIsSelf(Owner, &Blueprint))
		{
			return true;
		}
		const UClass* Wanted = AuthoritativeOrSelf(&Owner);
		for (const UClass* BlueprintClass : { Blueprint.SkeletonGeneratedClass.Get(), Blueprint.GeneratedClass.Get() })
		{
			if (BlueprintClass && BlueprintClass->ImplementsInterface(Wanted))
			{
				return true;
			}
		}
		// The Blueprint's own interface list answers even when the compiled classes have not relinked yet.
		for (const FBPInterfaceDescription& Implemented : Blueprint.ImplementedInterfaces)
		{
			const UClass* Interface = Implemented.Interface.Get();
			if (Interface && AuthoritativeOrSelf(Interface)->IsChildOf(Wanted))
			{
				return true;
			}
		}
		return false;
	}

	namespace
	{
		// A function of another Blueprint is judged by its compiled class, where the compiler has marked bound-event and timeline stubs internal.
		const UFunction* ResolveCompiledFunction(const UBlueprint& Blueprint, const UFunction& Function)
		{
			const UClass* Owner = Function.GetOwnerClass();
			if (Owner && !OwnerIsSelf(*Owner, &Blueprint))
			{
				const UClass* Authoritative = AuthoritativeOrSelf(Owner);
				if (const UFunction* Compiled = Authoritative ? Authoritative->FindFunctionByName(Function.GetFName()) : nullptr)
				{
					return Compiled;
				}
			}
			return &Function;
		}
	}

	FString MemberOperationRefusal(const FProperty& Property, const UClass& Scope, EReferenceVerb Verb, const UBlueprint& Accessor)
	{
		// Mirrors the palette's access filter: private members belong to their own class, protected ones to it and its subclasses.
		const UClass* PropertyOwner = Property.GetOwnerClass();
		const UClass* AccessorClass = AuthoritativeOrSelf(BlueprintSelfScope(Accessor));
		if (AccessorClass && PropertyOwner)
		{
			const UClass* Owner = AuthoritativeOrSelf(PropertyOwner);
			if (Property.HasMetaData(FBlueprintMetadata::MD_Private) && AccessorClass != Owner)
			{
				return FString::Printf(TEXT("is private to %s; only that class's own graphs can use it"), *GetTypeReference(*Owner));
			}
			if (Property.HasMetaData(FBlueprintMetadata::MD_Protected) && !AccessorClass->IsChildOf(Owner))
			{
				return FString::Printf(TEXT("is protected in %s; only that class and its subclasses can use it"), *GetTypeReference(*Owner));
			}
		}
		if (CastField<FMulticastDelegateProperty>(&Property))
		{
			const bool bAssignable = Property.HasAnyPropertyFlags(CPF_BlueprintAssignable);
			const bool bCallable = Property.HasAnyPropertyFlags(CPF_BlueprintCallable);
			switch (Verb)
			{
			case EReferenceVerb::Add:
				return bAssignable ? FString() : FString(TEXT("is not BlueprintAssignable"));
			case EReferenceVerb::Remove:
			case EReferenceVerb::Clear:
				return bAssignable || bCallable ? FString() : FString(TEXT("is neither BlueprintAssignable nor BlueprintCallable"));
			case EReferenceVerb::None:
				return bCallable ? FString() : FString(TEXT("is not BlueprintCallable"));
			default:
				return FString();
			}
		}
		if (!UBlueprintEditorLibrary::CanUserAccessVariable(&Property, &Scope, /*bForWrite*/ false))
		{
			return TEXT("is not accessible to Blueprints");
		}
		if (Verb == EReferenceVerb::Set && !UBlueprintEditorLibrary::CanUserAccessVariable(&Property, &Scope, /*bForWrite*/ true))
		{
			return TEXT("is read-only");
		}
		return FString();
	}

	bool IsNodeAllowedInGraph(UEdGraphNode& Node, UEdGraph& Graph, UBlueprint& Blueprint, FString& OutReasons)
	{
		OutReasons.Reset();
		if (!Node.IsCompatibleWithGraph(&Graph))
		{
			return false;
		}
		if (UK2Node_MacroInstance* MacroNode = Cast<UK2Node_MacroInstance>(&Node))
		{
			if (!MacroNode->CanPasteHere(&Graph))
			{
				OutReasons = TEXT("a macro cannot be used in its own graph, a latent macro needs an event graph, and a macro must come from this Blueprint or a macro library for its parent class");
				return false;
			}
		}
		else if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(&Node))
		{
			FBlueprintActionFilter Filter;
			Filter.Context.Graphs.Add(&Graph);
			Filter.Context.Blueprints.Add(&Blueprint);
			if (CallNode->IsActionFilteredOut(Filter))
			{
				OutReasons = TEXT("a latent call needs an event graph or a macro, an editor-only function needs an editor Blueprint, an impure call needs a graph that allows it, and a private or protected function belongs to its own class");
				return false;
			}
		}
		return true;
	}

	UEdGraph* FindOwnFunctionGraph(const UBlueprint& Blueprint, FName Name)
	{
		for (UEdGraph* FunctionGraph : Blueprint.FunctionGraphs)
		{
			if (FunctionGraph && FunctionGraph->GetFName() == Name)
			{
				return FunctionGraph;
			}
		}
		for (const FBPInterfaceDescription& Implemented : Blueprint.ImplementedInterfaces)
		{
			for (UEdGraph* InterfaceGraph : Implemented.Graphs)
			{
				if (InterfaceGraph && InterfaceGraph->GetFName() == Name)
				{
					return InterfaceGraph;
				}
			}
		}
		return nullptr;
	}

	bool ShouldImplementAsEvent(const UBlueprint& Blueprint, const UFunction& Declaration)
	{
		if (!UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(&Declaration) || FindOwnFunctionGraph(Blueprint, Declaration.GetFName()))
		{
			return false;
		}
		// A function a parent Blueprint implemented as a function graph is implemented as one again; a macro or an extra event graph page that
		// only shares the name is not an implementation.
		TArray<UBlueprint*> BlueprintChain;
		UBlueprint::GetBlueprintHierarchyFromClass(Blueprint.SkeletonGeneratedClass ? Blueprint.SkeletonGeneratedClass.Get() : Blueprint.GeneratedClass.Get(), BlueprintChain);
		for (const UBlueprint* ChainBlueprint : BlueprintChain)
		{
			if (ChainBlueprint && ChainBlueprint != &Blueprint && FindOwnFunctionGraph(*ChainBlueprint, Declaration.GetFName()))
			{
				return false;
			}
		}
		return true;
	}

	bool CanImplementAsEvent(const UBlueprint& Blueprint, const UFunction& Function)
	{
		// An event is implemented on the declaration an override chain starts from.
		const UFunction* Root = ResolveCompiledFunction(Blueprint, Function);
		while (const UFunction* Parent = Root->GetSuperFunction())
		{
			Root = Parent;
		}
		const UClass* RootOwner = Root->GetOwnerClass();
		return RootOwner && ShouldImplementAsEvent(Blueprint, *Root) && CanBlueprintOwnEvent(Blueprint, *RootOwner);
	}

	bool CanImplementFunction(const UBlueprint& Blueprint, const UFunction& Function)
	{
		const UFunction* Root = ResolveCompiledFunction(Blueprint, Function);
		while (const UFunction* Parent = Root->GetSuperFunction())
		{
			Root = Parent;
		}
		const UClass* RootOwner = Root->GetOwnerClass();
		return RootOwner && CanBlueprintOwnEvent(Blueprint, *RootOwner)
			&& (ShouldImplementAsEvent(Blueprint, *Root) || UEdGraphSchema_K2::CanKismetOverrideFunction(Root));
	}

	bool IsCallableFunction(const UBlueprint& Blueprint, const UFunction& Function)
	{
		return Function.GetOwnerClass() && ResolveCompiledFunction(Blueprint, Function)->HasAnyFunctionFlags(FUNC_BlueprintCallable);
	}

	UBlueprintNodeSpawner* SpawnerForFunction(const UFunction& Function)
	{
		// Reads spell an async factory only for a unique binding, so a tie here means hand-written text.
		if (UBlueprintNodeSpawner* Factory = FindFactorySpawner(&Function, nullptr))
		{
			return Factory;
		}
		return UBlueprintFunctionNodeSpawner::Create(&Function);
	}

	const UClass* CreationNodeClassForFunction(const UFunction& Function)
	{
		EnsureInvalidationSubscribed();
		if (const TWeakObjectPtr<UClass>* Cached = CreationClassCache.Find(FObjectKey(&Function)))
		{
			return Cached->Get();
		}
		const UBlueprintNodeSpawner* Spawner = SpawnerForFunction(Function);
		UClass* NodeClass = Spawner ? Spawner->NodeClass.Get() : nullptr;
		CreationClassCache.Add(FObjectKey(&Function), NodeClass);
		return NodeClass;
	}

	EReferenceVerb VerbForNodeClass(const UClass& NodeClass)
	{
		if (const FBuiltInNodeKind* Kind = FindBuiltInNodeKind(&NodeClass); Kind && Kind->Verb != EReferenceVerb::None)
		{
			return Kind->Verb;
		}
		// A switch class outside BlueprintGraph spells as the type it switches on, so it is known by that type.
		for (const TPair<FString, TArray<UClass*>>& Pair : SwitchClassesBySpelling())
		{
			if (Pair.Value.Contains(&NodeClass))
			{
				return EReferenceVerb::Switch;
			}
		}
		return EReferenceVerb::None;
	}

	bool IsMemberDelegateNodeClass(const UClass& NodeClass)
	{
		// Exact classes, like the verb rows: a subclass this list does not know is not read as a dispatcher node.
		return &NodeClass == UK2Node_CallDelegate::StaticClass() || &NodeClass == UK2Node_AddDelegate::StaticClass() || &NodeClass == UK2Node_AssignDelegate::StaticClass()
			|| &NodeClass == UK2Node_RemoveDelegate::StaticClass() || &NodeClass == UK2Node_ClearDelegate::StaticClass();
	}

	FString MacroReference(const UEdGraph& MacroGraph, const UBlueprint* Context)
	{
		const UBlueprint* Owner = Cast<UBlueprint>(MacroGraph.GetOuter());
		if (Owner && Owner == Context)
		{
			return FString(SelfOwner) + MemberSeparator + MacroGraph.GetName();
		}
		// A macro library generates no class, so the asset itself is the owner.
		const FString Package = Owner ? Owner->GetOutermost()->GetName() : FString();
		int32 SlashIndex = INDEX_NONE;
		const FString ShortName = Package.FindLastChar(AssetPathMarkChar, SlashIndex) ? Package.Mid(SlashIndex + 1) : Package;
		const FString Spelled = (Owner && Owner->GetName() != ShortName) ? Package + MemberSeparator + Owner->GetName() : Package;
		return Spelled + MemberSeparator + MacroGraph.GetName();
	}

	FString MemberReferenceText(const UClass& Owner, const FString& Member, const UBlueprint* Context)
	{
		return MemberOwnerSpelling(Owner, Context) + MemberSeparator + Member;
	}

	TConstArrayView<FBuiltInEntryPrefix> BuiltInEntryPrefixes()
	{
		static const FBuiltInEntryPrefix Prefixes[] = {
			{ CustomEventPrefix, EBuiltInEntry::Custom },
			{ SignatureEventPrefix, EBuiltInEntry::Signature },
			{ WidgetAnimationEventPrefix, EBuiltInEntry::WidgetAnimation },
		};
		return Prefixes;
	}

	TConstArrayView<FBuiltInNodeKind> BuiltInNodeKinds()
	{
		return BuiltInKinds;
	}

	const FBuiltInNodeKind* FindBuiltInNodeKind(const UClass* Class)
	{
		return Algo::FindByPredicate(BuiltInKinds, [Class](const FBuiltInNodeKind& Kind) { return Kind.NodeClass() == Class; });
	}

	bool IsBuiltInEntryClass(const UClass& Class)
	{
		return Algo::FindByPredicate(BuiltInKinds, [&Class](const FBuiltInNodeKind& Kind)
		{
			return Kind.Role != EBuiltInRole::Plain && (Kind.NodeClass() == &Class || (Kind.bIncludesSubclasses && Class.IsChildOf(Kind.NodeClass())));
		}) != nullptr;
	}

	const FBuiltInNodeKind* FindAnchorKind(const UClass& Class)
	{
		const FBuiltInNodeKind* Kind = FindBuiltInNodeKind(&Class);
		return Kind && Kind->Role == EBuiltInRole::Anchor ? Kind : nullptr;
	}

	FString NodeTokenForClassName(const UClass& NodeClass)
	{
		return NodeTokenMark + NodeClass.GetName().Mid(FCString::Strlen(NodeClassNamePrefix));
	}

	const FBuiltInNodeKind* FindAnchorKindForToken(const FString& Token)
	{
		return Algo::FindByPredicate(BuiltInKinds, [&Token](const FBuiltInNodeKind& Kind)
		{
			return Kind.Role == EBuiltInRole::Anchor && Token.Equals(NodeTokenForClassName(*Kind.NodeClass()), ESearchCase::CaseSensitive);
		});
	}

	FString DeclarationMessage(const FString& Spelled, const FBuiltInNodeKind& Anchor)
	{
		return FString::Printf(TEXT("\"%s\" is a declaration; create it with %s."), *Spelled, *Anchor.DeclaringFunction().ToString());
	}

	TConstArrayView<FSelectIndexWord> SelectIndexWords()
	{
		// Built on first use so the engine's category names exist before the table copies them.
		static const FSelectIndexWord Words[] = {
			{ TEXT("bool"), UEdGraphSchema_K2::PC_Boolean },
			{ TEXT("int"), UEdGraphSchema_K2::PC_Int },
			{ TEXT("byte"), UEdGraphSchema_K2::PC_Byte },
		};
		return Words;
	}

	const FSelectIndexWord* FindSelectIndexWord(FName Category)
	{
		return Algo::FindBy(SelectIndexWords(), Category, &FSelectIndexWord::Category);
	}

	const FSelectIndexWord* FindSelectIndexWord(const FString& Word)
	{
		return Algo::FindByPredicate(SelectIndexWords(), [&Word](const FSelectIndexWord& Row) { return Word.Equals(Row.Word, ESearchCase::CaseSensitive); });
	}

	bool DeclaresUnusableFamily(const UClass& Class)
	{
		// A built-in entry class keeps its own reading even when a family names it; a class that only derives from one does not.
		const FBuiltInNodeKind* Kind = FindBuiltInNodeKind(&Class);
		return IsExcludedFamilyClass(&Class) && !(Kind && Kind->Role != EBuiltInRole::Plain);
	}

	bool IsEntryHeadNodeClass(const UClass& Class)
	{
		return FindEntryFamilyForClass(&Class) || DeclaresUnusableFamily(Class) || Class.IsChildOf<UK2Node_ComponentBoundEvent>();
	}

	FString FamilyIdentityForNode(const UEdGraphNode& Node)
	{
		const IK2Node_EventNodeInterface* Named = Cast<IK2Node_EventNodeInterface>(&Node);
		return Named && FindEntryFamilyForClass(Node.GetClass()) ? Named->GetReferenceIdentity() : FString();
	}

	FString NodeFamilyIdentityForNode(const UEdGraphNode& Node)
	{
		const IK2Node_ReferenceIdentityInterface* Named = Cast<IK2Node_ReferenceIdentityInterface>(&Node);
		return Named && FindNodeFamilyForClass(Node.GetClass()) ? Named->GetReferenceIdentity() : FString();
	}

	UClass* BlueprintSelfScope(const UBlueprint& Blueprint)
	{
		return Blueprint.SkeletonGeneratedClass ? Blueprint.SkeletonGeneratedClass.Get() : Blueprint.GeneratedClass.Get();
	}

	bool ReadWidgetAnimationEventFields(const UEdGraphNode& Node, FWidgetAnimationEventFields& OutFields)
	{
		const UClass* NodeClass = WidgetAnimationEventClass();
		if (!NodeClass || !Node.IsA(NodeClass))
		{
			return false;
		}
		const FNameProperty* AnimationProperty = FindFProperty<FNameProperty>(NodeClass, TEXT("AnimationPropertyName"));
		const FNameProperty* UserTagProperty = FindFProperty<FNameProperty>(NodeClass, TEXT("UserTag"));
		const FEnumProperty* ActionProperty = FindFProperty<FEnumProperty>(NodeClass, TEXT("Action"));
		if (!AnimationProperty || !UserTagProperty || !ActionProperty || !ActionProperty->GetEnum())
		{
			return false;
		}
		OutFields.Animation = AnimationProperty->GetPropertyValue_InContainer(&Node);
		OutFields.UserTag = UserTagProperty->GetPropertyValue_InContainer(&Node);
		const int64 ActionValue = ActionProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ActionProperty->ContainerPtrToValuePtr<void>(&Node));
		OutFields.Action = ActionProperty->GetEnum()->GetNameStringByValue(ActionValue);
		return !OutFields.Animation.IsNone() && !OutFields.Action.IsEmpty();
	}

	FString MakeWidgetAnimationEventIdentity(const FWidgetAnimationEventFields& Fields)
	{
		const FString Animation = Fields.Animation.ToString();
		const FString UserTag = Fields.UserTag.IsNone() ? FString() : Fields.UserTag.ToString();
		if (Animation.Contains(PartSeparator) || Fields.Action.Contains(PartSeparator) || UserTag.Contains(PartSeparator))
		{
			return FString();
		}
		FString Identity = WidgetAnimationEventPrefix + Animation + PartSeparator + Fields.Action;
		if (!UserTag.IsEmpty())
		{
			Identity += PartSeparator + UserTag;
		}
		return Identity;
	}

	bool ParseWidgetAnimationEventIdentity(const FString& Body, FWidgetAnimationEventFields& OutFields, FString& OutError)
	{
		TArray<FString> Parts;
		Body.Mid(FCString::Strlen(WidgetAnimationEventPrefix)).ParseIntoArray(Parts, PartSeparator, /*bCullEmpty*/ false);
		if (!Body.StartsWith(WidgetAnimationEventPrefix, ESearchCase::CaseSensitive) || Parts.Num() < 2 || Parts.Num() > 3
			|| Parts.ContainsByPredicate([](const FString& Part) { return Part.IsEmpty(); }))
		{
			OutError = FString::Printf(TEXT("\"%s\" is not a widget animation event. Spell %s<Animation>%sStarted or %s<Animation>%sFinished, with %s<UserTag> after it for a tagged one."),
				*Body, WidgetAnimationEventPrefix, PartSeparator, WidgetAnimationEventPrefix, PartSeparator, PartSeparator);
			return false;
		}
		// FName asserts on a name too long to hold, so an overlong part is refused before it becomes one.
		const TPair<int32, const TCHAR*> NameParts[] = { { 0, TEXT("animation name") }, { 2, TEXT("user tag") } };
		for (const TPair<int32, const TCHAR*>& NamePart : NameParts)
		{
			FString LengthError;
			if (Parts.IsValidIndex(NamePart.Key) && !CheckNameLength(Parts[NamePart.Key], LengthError))
			{
				OutError = FString::Printf(TEXT("\"%s...\": the %s is too long. %s"), *Body.Left(60), NamePart.Value, *LengthError);
				return false;
			}
		}
		OutFields.Animation = FName(*Parts[0]);
		OutFields.Action = Parts[1];
		OutFields.UserTag = Parts.IsValidIndex(2) ? FName(*Parts[2]) : NAME_None;
		return true;
	}

	const UClass* MemberAccessScope(const UClass& Owner, const UBlueprint& Blueprint)
	{
		const UClass* SelfScope = OwnerIsSelf(Owner, &Blueprint) ? BlueprintSelfScope(Blueprint) : nullptr;
		return SelfScope ? SelfScope : AuthoritativeOrSelf(&Owner);
	}

	const TMap<FString, TArray<UClass*>>& SwitchClassesBySpelling()
	{
		EnsureInvalidationSubscribed();
		if (!SwitchClassCache.IsSet())
		{
			SwitchClassCache.Emplace();
			for (TObjectIterator<UClass> It; It; ++It)
			{
				if (!It->IsChildOf(UK2Node_Switch::StaticClass())
					|| It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
					|| It->IsChildOf(UK2Node_SwitchEnum::StaticClass()))
				{
					continue;
				}
				// No selection sub-object (int, string, name) keeps the alias heads, so those classes never land here.
				const UK2Node_Switch* Defaults = CastChecked<UK2Node_Switch>(It->GetDefaultObject());
				if (const UObject* SelectionType = Defaults->GetPinType().PinSubCategoryObject.Get())
				{
					SwitchClassCache->FindOrAdd(GetTypeReference(*SelectionType)).Add(*It);
				}
			}
			for (TPair<FString, TArray<UClass*>>& Pair : *SwitchClassCache)
			{
				Pair.Value.Sort([](const UClass& A, const UClass& B) { return A.GetName() < B.GetName(); });
			}
		}
		return *SwitchClassCache;
	}

	FString SwitchTypeSpelling(const UEdGraphNode* Node)
	{
		const UK2Node_Switch* SwitchNode = Cast<UK2Node_Switch>(Node);
		if (!SwitchNode || Node->IsA<UK2Node_SwitchEnum>())
		{
			return FString();
		}
		const UObject* SelectionType = SwitchNode->GetPinType().PinSubCategoryObject.Get();
		if (!SelectionType)
		{
			return FString();
		}
		const FString Spelling = GetTypeReference(*SelectionType);
		const TArray<UClass*>* Candidates = SwitchClassesBySpelling().Find(Spelling);
		// Two switch classes over one selection type cannot be told apart by the spelling, so neither spells it.
		const bool bUnique = Candidates && Candidates->Num() == 1 && (*Candidates)[0] == Node->GetClass();
		return bUnique ? Spelling : FString();
	}

	FString SelectIndexSpelling(const UEdGraphNode* Node)
	{
		const UK2Node_Select* Select = Cast<UK2Node_Select>(Node);
		// A node whose pins were never allocated has no index pin, and GetIndexPin asserts on that.
		const UEdGraphPin* IndexPin = Select ? Select->GetIndexPinUnchecked() : nullptr;
		if (!IndexPin)
		{
			return FString();
		}
		if (const UEnum* Enum = Cast<UEnum>(IndexPin->PinType.PinSubCategoryObject.Get()))
		{
			return GetTypeReference(*Enum);
		}
		const FSelectIndexWord* Word = FindSelectIndexWord(IndexPin->PinType.PinCategory);
		return Word ? FString(Word->Word) : FString();
	}

	FString ReferenceForNode(const UEdGraphNode& Node)
	{
		// Anchors are declarations; their reference names the type and GetNodeAnchorName names the instance.
		if (const FBuiltInNodeKind* Anchor = FindAnchorKind(*Node.GetClass()))
		{
			return NodeTokenForClassName(*Anchor->NodeClass());
		}

		UEdGraph* Graph = Node.GetGraph();
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			return FString();
		}

		// Entry points read back as "entry <identity>"; one with no spelling reads back as nothing rather than as a palette fallback.
		if (IsEntryPointNode(Node))
		{
			const FString Identity = EntryIdentityForNode(Node, *Blueprint);
			return Identity.IsEmpty() ? FString() : MakeReference(EReferenceVerb::Entry, Identity);
		}

		// A node kind that names itself reads back as its identity, and as nothing when its family was excluded.
		if (FindNodeFamilyForClass(Node.GetClass()) || DeclaresUnusableFamily(*Node.GetClass()))
		{
			return NodeFamilyIdentityForNode(Node);
		}

		// An operator reference would recreate a plain call node, so operators stay unnamed until their shorthand is ported.
		if (Node.IsA<UK2Node_PromotableOperator>())
		{
			return FString();
		}

		// A variable names its member even before the Blueprint compiles; nothing here reads the compiled class.
		if (Node.IsA<UK2Node_VariableGet>() || Node.IsA<UK2Node_VariableSet>())
		{
			const UK2Node_Variable& VariableNode = static_cast<const UK2Node_Variable&>(Node);
			if (!VariableNode.GetVarName().IsNone())
			{
				const FString Body = VariableBody(VariableNode, *Blueprint);
				return Body.IsEmpty() ? FString() : MakeReference(Node.IsA<UK2Node_VariableSet>() ? EReferenceVerb::Set : EReferenceVerb::None, Body);
			}
		}

		// A typed select spells its index type; the plain token cannot carry it.
		if (const FString IndexSpelling = SelectIndexSpelling(&Node); !IndexSpelling.IsEmpty())
		{
			return MakeReference(EReferenceVerb::Select, IndexSpelling);
		}

		if (const FString* Token = NodeTokenForClass(*Node.GetClass()))
		{
			return *Token;
		}

		const FString MemberReference = MemberKindReference(Node, *Blueprint);
		if (!MemberReference.IsEmpty())
		{
			return MemberReference;
		}

		return FString();
	}

	FString AnchorNameForNode(const UEdGraphNode& Node)
	{
		if (const UK2Node_Timeline* Timeline = Cast<UK2Node_Timeline>(&Node))
		{
			return Timeline->TimelineName.IsNone() ? FString() : Timeline->TimelineName.ToString();
		}
		if (const UK2Node_AddComponent* AddComponent = Cast<UK2Node_AddComponent>(&Node))
		{
			// The template name pin is hidden, which FindPin still reaches.
			const UEdGraphPin* TemplateNamePin = AddComponent->GetTemplateNamePin();
			return TemplateNamePin ? TemplateNamePin->DefaultValue : FString();
		}
		return FString();
	}

	int32 CreationClassCacheCount()
	{
		return CreationClassCache.Num();
	}

	void ClearCreationClassCache()
	{
		CreationClassCache.Reset();
	}

	void ClearSwitchClassCache()
	{
		SwitchClassCache.Reset();
	}

	void ResetNodeReferenceCaches()
	{
		ClearSwitchClassCache();
		ClearCreationClassCache();
	}
}

namespace UE::BlueprintReferences
{
	FString GetNodeReference(const UEdGraphNode& Node)
	{
		return Private::ReferenceForNode(Node);
	}

	FString GetNodeAnchorName(const UEdGraphNode& Node)
	{
		return Private::AnchorNameForNode(Node);
	}

	FString GetMemberReference(const UField& Member, const UBlueprint* Context)
	{
		const UClass* Owner = Member.GetOwnerClass();
		return Owner ? Private::MemberReferenceText(*Owner, MemberSpelling(Member), Context) : FString();
	}

	FString GetMemberReference(const FField& Member, const UBlueprint* Context)
	{
		const UClass* Owner = Member.GetOwnerClass();
		return Owner ? Private::MemberReferenceText(*Owner, MemberSpelling(Member), Context) : FString();
	}
}
