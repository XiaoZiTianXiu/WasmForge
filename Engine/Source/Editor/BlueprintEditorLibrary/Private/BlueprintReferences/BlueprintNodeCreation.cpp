// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintNodeReferences.h"

#include "Algo/Find.h"
#include "BlueprintActionFilter.h"
#include "BlueprintBoundEventNodeSpawner.h"
#include "BlueprintComponentNodeSpawner.h"
#include "BlueprintDelegateNodeSpawner.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintEventNodeSpawner.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintReferences/BlueprintEntryFamilies.h"
#include "BlueprintReferences/BlueprintPaletteIndex.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "BlueprintVariableNodeSpawner.h"
#include "Components/ActorComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/MemberReference.h"
#include "Engine/TimelineTemplate.h"
#include "GameFramework/Actor.h"
#include "K2Node.h"
#include "K2Node_AddComponent.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_ClassDynamicCast.h"
#include "K2Node_ClearDelegate.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EventNodeInterface.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "K2Node_EnumLiteral.h"
#include "K2Node_Event.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_GetClassDefaults.h"
#include "K2Node_GetNumEnumEntries.h"
#include "K2Node_GetSubsystem.h"
#include "K2Node_InputKey.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_Message.h"
#include "K2Node_RemoveDelegate.h"
#include "K2Node_Select.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_StructOperation.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_Timeline.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/KismetNameValidators.h"
#include "ScopedTransaction.h"
#include "Subsystems/Subsystem.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

namespace UE::BlueprintReferences::Private
{
	namespace
	{
		struct FCreateContext
		{
			UEdGraph& Graph;
			UBlueprint& Blueprint;
			FVector2D Location;
			FString& OutError;
			// What the caller typed, for messages from helpers that only see the context.
			const FString& Input;
			// Set when a placement rule refuses; any other refusal leaves it alone.
			ECreateRefusal& Refusal;
		};

		// Our own functions as the messages name them, so a rename follows.
		FString CreateEntryPointName()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString();
		}
		FString CreateNodeFromReferenceName()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateNodeFromReference).ToString();
		}
		FString FindNodeReferencesName()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, FindNodeReferences).ToString();
		}
		FString AddFunctionGraphName()
		{
			return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddFunctionGraph).ToString();
		}

		// "entry <Body>", the spelling CreateEntryPoint takes and GetNodeReference returns.
		FString EntrySpelling(const FString& Body)
		{
			return MakeReference(EReferenceVerb::Entry, Body);
		}

		UClass* SelfScope(const UBlueprint& Blueprint)
		{
			return BlueprintSelfScope(Blueprint);
		}

		UEdGraphNode* FinishSpawn(UEdGraphNode* Node)
		{
			if (Node)
			{
				FinishNodeSpawn(*Node);
			}
			return Node;
		}

		bool RequireCompatibleNode(const FCreateContext& Context, const FString& Reference, UEdGraphNode* Node)
		{
			FString Reasons;
			if (!Node || IsNodeAllowedInGraph(*Node, Context.Graph, Context.Blueprint, Reasons))
			{
				return true;
			}
			Context.Refusal = ECreateRefusal::Placement;
			Context.OutError = Reasons.IsEmpty()
				? FString::Printf(TEXT("\"%s\" cannot be placed in graph \"%s\": this kind of node is not allowed there."), *Reference, *Context.Graph.GetName())
				: FString::Printf(TEXT("\"%s\" cannot be placed in graph \"%s\": this kind of node is not allowed there (%s)."), *Reference, *Context.Graph.GetName(), *Reasons);
			return false;
		}

		bool RequireCompatibleGraph(const FCreateContext& Context, const FString& Reference, const UClass& NodeClass)
		{
			return RequireCompatibleNode(Context, Reference, Cast<UEdGraphNode>(NodeClass.GetDefaultObject()));
		}

		enum class ESpawnerOwner : uint8
		{
			// Made for this one creation.
			Library,
			ActionDatabase,
		};

		// Every spawner-based creator except the event ones (InvokeEventSpawner) passes through here, so a node kind the graph refuses is refused
		// before anything is spawned. The spawner's template node is judged, since it is configured as the real one will be; a spawner with
		// none falls back to the node class defaults.
		UEdGraphNode* InvokeGated(const FCreateContext& Context, const UBlueprintNodeSpawner& Spawner, ESpawnerOwner Owner)
		{
			const IBlueprintNodeBinder::FBindingSet NoBindings;
			UEdGraphNode* Judged = nullptr;
			{
				const FTemplateCacheScope TemplateScope;
				Judged = Spawner.GetTemplateNode(&Context.Graph, NoBindings);
			}
			if (!Judged && Spawner.NodeClass)
			{
				Judged = Cast<UEdGraphNode>(Spawner.NodeClass->GetDefaultObject());
			}
			const bool bAllowed = RequireCompatibleNode(Context, Context.Input, Judged);
			// The shared cache keeps a template until its spawner is destroyed, and the template references what it names, so a delete of
			// that asset would refuse until the next garbage collection.
			if (Owner == ESpawnerOwner::Library)
			{
				Spawner.ClearCachedTemplateNode();
			}
			if (!bAllowed)
			{
				return nullptr;
			}
			return FinishSpawn(Spawner.Invoke(&Context.Graph, NoBindings, Context.Location));
		}

		bool RequireEventGraph(const FCreateContext& Context, const FString& Reference)
		{
			if (FBlueprintEditorUtils::IsEventGraph(&Context.Graph))
			{
				return true;
			}
			Context.OutError = FString::Printf(TEXT("\"%s\" is an event, and events need an event graph; \"%s\" is not one."),
				*Reference, *Context.Graph.GetName());
			return false;
		}

		// Spawns a plain node whose identity is applied before pins are allocated, the way the palette would.
		UEdGraphNode* SpawnConfigured(const FCreateContext& Context, UClass* NodeClass, TFunction<void(UEdGraphNode*)> Configure)
		{
			UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(NodeClass);
			Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda(
				[Configure = MoveTemp(Configure)](UEdGraphNode* NewNode, bool bIsTemplateNode)
				{
					Configure(NewNode);
				});
			return InvokeGated(Context, *Spawner, ESpawnerOwner::Library);
		}

		// Left to choose, the function spawner keeps the specialized node classes metadata-driven native functions need.
		UEdGraphNode* AddMemberFunctionCallNode(const FCreateContext& Context, UFunction* Function, TSubclassOf<UK2Node_CallFunction> NodeClass = nullptr)
		{
			UBlueprintNodeSpawner* Spawner = NodeClass ? UBlueprintFunctionNodeSpawner::Create(NodeClass, Function) : SpawnerForFunction(*Function);
			return InvokeGated(Context, *Spawner, Spawner == FindFactorySpawner(Function, nullptr) ? ESpawnerOwner::ActionDatabase : ESpawnerOwner::Library);
		}

		// Built as the editor's delegate action builds it, whichever way the owner is spelled.
		UEdGraphNode* AddMemberDelegateNode(const FCreateContext& Context, TSubclassOf<UK2Node_BaseMCDelegate> NodeClass, const FMulticastDelegateProperty* Property)
		{
			return InvokeGated(Context, *UBlueprintDelegateNodeSpawner::Create(NodeClass, Property), ESpawnerOwner::Library);
		}

		// A sparse class data member has no owner class, so the class that reads it stands in.
		UEdGraphNode* AddMemberVariableNode(const FCreateContext& Context, bool bSet, const FProperty* Property, UClass* SparseOwner, bool bExplicitTarget)
		{
			TSubclassOf<UK2Node_Variable> NodeClass = bSet ? UK2Node_VariableSet::StaticClass() : UK2Node_VariableGet::StaticClass();
			if (bExplicitTarget)
			{
				UClass* Owner = Property->GetOwnerClass();
				return SpawnConfigured(Context, NodeClass,
					[Property, Owner](UEdGraphNode* NewNode)
					{
						CastChecked<UK2Node_Variable>(NewNode)->SetFromProperty(Property, /*bSelfContext*/ false, Owner);
					});
			}
			UBlueprintVariableNodeSpawner* Spawner = UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(
				NodeClass, Property, nullptr, SparseOwner);
			return InvokeGated(Context, *Spawner, ESpawnerOwner::Library);
		}

		// A collapsed graph inside a function sees the function's locals, so scope lookups start from the top-level graph.
		UEdGraph& ScopeGraph(UEdGraph& Graph)
		{
			UEdGraph* TopLevel = FBlueprintEditorUtils::GetTopLevelGraph(&Graph);
			return TopLevel ? *TopLevel : Graph;
		}

		FString LocalNamesText(UEdGraph& Graph)
		{
			TArray<FString> Names;
			TArray<UK2Node_FunctionEntry*> EntryNodes;
			ScopeGraph(Graph).GetNodesOfClass(EntryNodes);
			if (!EntryNodes.IsEmpty())
			{
				for (const FBPVariableDescription& Local : EntryNodes[0]->LocalVariables)
				{
					Names.Add(Local.VarName.ToString());
				}
			}
			return FString::Printf(TEXT("[%s]"), *FString::Join(Names, TEXT(", ")));
		}

		UEdGraphNode* AddLocalVariableNode(const FCreateContext& Context, bool bSet, const FString& Name)
		{
			const FName LocalName(*Name);
			UBlueprint* Blueprint = &Context.Blueprint;
			UEdGraph* Graph = &ScopeGraph(Context.Graph);
			UBlueprintVariableNodeSpawner* Spawner = nullptr;
			if (FBPVariableDescription* Description = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, LocalName))
			{
				FMemberReference Reference;
				Reference.SetLocalMember(LocalName, Graph->GetName(), Description->VarGuid);
				Spawner = UBlueprintVariableNodeSpawner::CreateFromLocal(
					bSet ? UK2Node_VariableSet::StaticClass() : UK2Node_VariableGet::StaticClass(),
					Graph, *Description, Reference.ResolveMember<FProperty>(Blueprint->SkeletonGeneratedClass));
			}
			else if (!bSet)
			{
				// A getter also resolves the enclosing function's input parameters.
				const UFunction* SkeletonFunction = Blueprint->SkeletonGeneratedClass
					? Blueprint->SkeletonGeneratedClass->FindFunctionByName(Graph->GetFName()) : nullptr;
				if (SkeletonFunction)
				{
					for (TFieldIterator<FProperty> ParamIt(SkeletonFunction); ParamIt && (ParamIt->PropertyFlags & CPF_Parm); ++ParamIt)
					{
						const bool bIsInput = !ParamIt->HasAnyPropertyFlags(CPF_ReturnParm)
							&& (!ParamIt->HasAnyPropertyFlags(CPF_OutParm) || ParamIt->HasAnyPropertyFlags(CPF_ReferenceParm));
						if (bIsInput && ParamIt->GetFName() == LocalName)
						{
							Spawner = UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(
								UK2Node_VariableGet::StaticClass(), *ParamIt, Graph);
							break;
						}
					}
				}
			}
			if (!Spawner)
			{
				return nullptr;
			}
			return InvokeGated(Context, *Spawner, ESpawnerOwner::Library);
		}

		// Macros live on the Blueprint asset rather than a class, and a macro library generates no class at all.
		UBlueprint* ResolveOwnerBlueprint(const FString& Owner)
		{
			if (!Owner.StartsWith(AssetPathMark, ESearchCase::CaseSensitive))
			{
				return nullptr;
			}
			FString TooLong;
			if (!CheckNameLength(Owner, TooLong))
			{
				return nullptr;
			}
			return LoadObject<UBlueprint>(nullptr, *ObjectPathForAsset(Owner), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}

		UEdGraph* FindMacroGraph(const UBlueprint* Source, FName Name)
		{
			if (!Source)
			{
				return nullptr;
			}
			for (UEdGraph* Macro : Source->MacroGraphs)
			{
				if (Macro && Macro->GetFName() == Name)
				{
					return Macro;
				}
			}
			return nullptr;
		}

		UEdGraphNode* AddMacroInstanceNode(const FCreateContext& Context, UEdGraph* MacroGraph)
		{
			return SpawnConfigured(Context, UK2Node_MacroInstance::StaticClass(),
				[MacroGraph](UEdGraphNode* NewNode)
				{
					CastChecked<UK2Node_MacroInstance>(NewNode)->SetMacroGraph(MacroGraph);
				});
		}

		// Candidate names for an error message: the class's own members first, since inherited ones would crowd them out of the cap.
		FString PropertyCandidatesText(const UStruct* Scope, bool bDispatchers, const UBlueprint& Accessor)
		{
			constexpr int32 MaxListed = 10;
			TArray<FString> Own, Inherited;
			const UClass* ScopeClass = Cast<UClass>(Scope);
			for (TFieldIterator<FProperty> It(Scope); It; ++It)
			{
				// Only what a reference can act on is a candidate.
				const bool bUsable = !ScopeClass || MemberOperationRefusal(**It, *ScopeClass, bDispatchers ? EReferenceVerb::Remove : EReferenceVerb::None, Accessor).IsEmpty();
				if (bUsable && (CastField<FMulticastDelegateProperty>(*It) != nullptr) == bDispatchers)
				{
					(It->GetOwnerStruct() == Scope ? Own : Inherited).Add(MemberSpelling(**It));
				}
			}
			Own.Sort();
			Inherited.Sort();
			Own.Append(Inherited);
			const bool bTruncated = Own.Num() > MaxListed;
			if (bTruncated)
			{
				Own.SetNum(MaxListed);
			}
			return FString::Join(Own, TEXT(", ")) + (bTruncated ? TEXT(", ...") : TEXT(""));
		}

		// Refuses an operation the editor's menu would not offer on this member, so a reference cannot reach what Blueprints may not touch.
		bool RequireMemberOperation(const FCreateContext& Context, const FString& Reference, const FProperty& Property, const UClass& Scope, EReferenceVerb Verb)
		{
			const FString Reason = MemberOperationRefusal(Property, Scope, Verb, Context.Blueprint);
			if (Reason.IsEmpty())
			{
				return true;
			}
			Context.Refusal = ECreateRefusal::Placement;
			Context.OutError = FString::Printf(TEXT("\"%s\": \"%s\" %s. Variables include: %s. Event dispatchers include: %s."),
				*Reference, *MemberSpelling(Property), *Reason, *PropertyCandidatesText(&Scope, false, Context.Blueprint), *PropertyCandidatesText(&Scope, true, Context.Blueprint));
			return false;
		}

		// Mirror of UK2Node_BreakStruct::CanBeBroken, which the engine declares without export.
		bool CanBreakStruct(const UScriptStruct* Struct)
		{
			if (!Struct || Struct->HasMetaData(FBlueprintMetadata::MD_NativeBreakFunction)
				|| !UEdGraphSchema_K2::IsAllowableBlueprintVariableType(Struct))
			{
				return false;
			}
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				FEdGraphPinType Unused;
				if (It->HasAnyPropertyFlags(CPF_BlueprintVisible) && Schema->ConvertPropertyToPinType(*It, Unused))
				{
					return true;
				}
			}
			return false;
		}

		UEdGraphNode* AddStructOpNode(const FCreateContext& Context, const FString& Reference, EReferenceVerb Verb, const FString& Spelling)
		{
			UScriptStruct* Struct = Cast<UScriptStruct>(ResolveTypeReference(Spelling, *UScriptStruct::StaticClass(), Context.OutError));
			if (!Struct)
			{
				return nullptr;
			}
			// The same gates the editor's menu applies; a refused struct has a better spelling.
			if (Verb == EReferenceVerb::Break)
			{
				if (!CanBreakStruct(Struct))
				{
					Context.OutError = FString::Printf(
						TEXT("\"%s\" cannot break \"%s\": it has a native break function or no readable members."), *Reference, *Spelling);
					return nullptr;
				}
			}
			else if (!UK2Node_MakeStruct::CanBeMade(Struct))
			{
				Context.OutError = FString::Printf(
					TEXT("\"%s\" cannot %s \"%s\": it has a native make function or is not a Blueprint type."),
					*Reference, VerbWord(Verb), *Spelling);
				return nullptr;
			}
			UClass* NodeClass = UK2Node_MakeStruct::StaticClass();
			if (Verb == EReferenceVerb::Break)
			{
				NodeClass = UK2Node_BreakStruct::StaticClass();
			}
			else if (Verb == EReferenceVerb::SetMembers)
			{
				NodeClass = UK2Node_SetFieldsInStruct::StaticClass();
			}
			return SpawnConfigured(Context, NodeClass,
				[Struct](UEdGraphNode* NewNode)
				{
					CastChecked<UK2Node_StructOperation>(NewNode)->StructType = Struct;
				});
		}

		// The enum switch for an enum, else the switch class whose selection pin carries the named type.
		UEdGraphNode* AddSwitchTypeNode(const FCreateContext& Context, const FString& Spelling)
		{
			FString EnumError;
			// No menu-permission gate: an existing switch over any enum must round-trip.
			if (UEnum* Enum = Cast<UEnum>(ResolveTypeReference(Spelling, *UEnum::StaticClass(), EnumError)))
			{
				return SpawnConfigured(Context, UK2Node_SwitchEnum::StaticClass(),
					[Enum](UEdGraphNode* NewNode)
					{
						CastChecked<UK2Node_SwitchEnum>(NewNode)->SetEnum(Enum);
					});
			}
			const TMap<FString, TArray<UClass*>>& SwitchClasses = SwitchClassesBySpelling();
			const TArray<UClass*>* Candidates = SwitchClasses.Find(Spelling);
			if (!Candidates)
			{
				TArray<FString> Available;
				SwitchClasses.GenerateKeyArray(Available);
				Available.Sort();
				Context.OutError = FString::Printf(
					TEXT("\"%s\" is not a switchable type. %s Non-enum switch types here: %s. ")
					TEXT("Integer, string and name switches are created from their \"|\" tokens."),
					*Spelling, *EnumError, *FString::Join(Available, TEXT(", ")));
				return nullptr;
			}
			if (Candidates->Num() > 1)
			{
				TArray<FString> Names;
				for (const UClass* Candidate : *Candidates)
				{
					Names.Add(Candidate->GetName());
				}
				Context.OutError = FString::Printf(
					TEXT("\"%s\" is switched on by more than one node class (%s); the reference cannot pick one."),
					*Spelling, *FString::Join(Names, TEXT(", ")));
				return nullptr;
			}
			return SpawnConfigured(Context, (*Candidates)[0], [](UEdGraphNode*) {});
		}

		UEdGraphNode* AddSelectNode(const FCreateContext& Context, const FString& Spelling)
		{
			FName IndexCategory;
			if (const FSelectIndexWord* Word = FindSelectIndexWord(Spelling))
			{
				IndexCategory = Word->Category;
			}
			UEnum* Enum = nullptr;
			if (IndexCategory.IsNone())
			{
				FString EnumError;
				Enum = Cast<UEnum>(ResolveTypeReference(Spelling, *UEnum::StaticClass(), EnumError));
				if (!Enum)
				{
					TArray<FString> Words;
					for (const FSelectIndexWord& Row : SelectIndexWords())
					{
						Words.Add(Row.Word);
					}
					Context.OutError = FString::Printf(TEXT("\"%s %s\" takes %s or an enum. %s"), VerbWord(EReferenceVerb::Select), *Spelling, *FString::Join(Words, TEXT(", ")), *EnumError);
					return nullptr;
				}
				IndexCategory = UEdGraphSchema_K2::PC_Byte;
			}
			UEdGraphNode* Node = SpawnConfigured(Context, UK2Node_Select::StaticClass(), [](UEdGraphNode*) {});
			UK2Node_Select* SelectNode = Cast<UK2Node_Select>(Node);
			UEdGraphPin* IndexPin = SelectNode ? SelectNode->GetIndexPin() : nullptr;
			// The node derives its enum and option pins from the index pin's type, as it does when a wire retypes the pin.
			if (IndexPin && (IndexPin->PinType.PinCategory != IndexCategory || IndexPin->PinType.PinSubCategoryObject != Enum))
			{
				IndexPin->PinType.PinCategory = IndexCategory;
				IndexPin->PinType.PinSubCategory = NAME_None;
				IndexPin->PinType.PinSubCategoryObject = Enum;
				SelectNode->ChangePinType(IndexPin);
			}
			return Node;
		}

		UEdGraphNode* AddEnumOpNode(const FCreateContext& Context, EReferenceVerb Verb, const FString& Spelling)
		{
			UEnum* Enum = Cast<UEnum>(ResolveTypeReference(Spelling, *UEnum::StaticClass(), Context.OutError));
			if (!Enum)
			{
				return nullptr;
			}
			// The customize delegate runs before AllocateDefaultPins, which foreach needs.
			if (Verb == EReferenceVerb::EnumCount)
			{
				return SpawnConfigured(Context, UK2Node_GetNumEnumEntries::StaticClass(),
					[Enum](UEdGraphNode* NewNode)
					{
						CastChecked<UK2Node_GetNumEnumEntries>(NewNode)->Enum = Enum;
					});
			}
			if (Verb == EReferenceVerb::ForEach)
			{
				return SpawnConfigured(Context, UK2Node_ForEachElementInEnum::StaticClass(),
					[Enum](UEdGraphNode* NewNode)
					{
						CastChecked<UK2Node_ForEachElementInEnum>(NewNode)->Enum = Enum;
					});
			}
			return SpawnConfigured(Context, UK2Node_EnumLiteral::StaticClass(),
				[Enum](UEdGraphNode* NewNode)
				{
					CastChecked<UK2Node_EnumLiteral>(NewNode)->Enum = Enum;
				});
		}

		// Returns the optional-pin records of a class defaults node.
		TArray<FOptionalPinFromProperty>* OptionalPinRecords(UK2Node_GetClassDefaults& Node)
		{
			FArrayProperty* Array = CastField<FArrayProperty>(Node.GetClass()->FindPropertyByName(UK2Node_GetClassDefaults::GetShowPinForPropertiesPropertyName()));
			const FStructProperty* Element = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
			if (!Element || Element->Struct != FOptionalPinFromProperty::StaticStruct())
			{
				return nullptr;
			}
			return Array->ContainerPtrToValuePtr<TArray<FOptionalPinFromProperty>>(&Node);
		}

		UEdGraphNode* AddClassDefaultsNode(const FCreateContext& Context, const FString& Spelling)
		{
			UClass* Class = ResolveOwnerReference(Spelling, Context.OutError);
			if (!Class)
			{
				return nullptr;
			}
			UK2Node_GetClassDefaults* Node = Cast<UK2Node_GetClassDefaults>(SpawnConfigured(Context, UK2Node_GetClassDefaults::StaticClass(), [](UEdGraphNode*) {}));
			if (UEdGraphPin* ClassPin = Node ? Node->FindClassPin() : nullptr)
			{
				// The pin default is the node's identity; the change hook grows the output pins.
				ClassPin->DefaultObject = Class;
				Node->PinDefaultValueChanged(ClassPin);
			}
			// The engine default shows the class's own members, which would hand every read pins its reference never named.
			if (TArray<FOptionalPinFromProperty>* Records = Node ? OptionalPinRecords(*Node) : nullptr)
			{
				for (FOptionalPinFromProperty& Record : *Records)
				{
					Record.bShowPin = false;
				}
				Node->ReconstructNode();
			}
			return Node;
		}

		// The getter classes the engine defines: the base getter and every concrete class derived from it. The player controller getter has a verb of its own.
		TArray<UClass*> SubsystemGetterClasses(bool bFromPlayerController)
		{
			TArray<UClass*> Getters = { UK2Node_GetSubsystem::StaticClass() };
			GetDerivedClasses(UK2Node_GetSubsystem::StaticClass(), Getters);
			Getters.RemoveAll([bFromPlayerController](const UClass* Getter)
			{
				return Getter->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) || Getter->IsChildOf<UK2Node_GetSubsystemFromPC>() != bFromPlayerController;
			});
			return Getters;
		}

		bool AnyGetterTakes(const TArray<UClass*>& Getters, const UClass* Subsystem)
		{
			return Subsystem && Getters.ContainsByPredicate([Subsystem](const UClass* Getter) { return Getter->GetDefaultObject<UK2Node_GetSubsystem>()->CanGetSubsystem(Subsystem); });
		}

		// The subsystem classes the getters are written for: each one a getter takes whose parent no getter takes.
		FString SupportedSubsystemBases(const TArray<UClass*>& Getters)
		{
			TArray<FString> Bases;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				if (It->IsChildOf<USubsystem>() && AnyGetterTakes(Getters, *It) && !AnyGetterTakes(Getters, It->GetSuperClass()))
				{
					Bases.Add(It->GetName());
				}
			}
			Bases.Sort();
			return FString::Join(Bases, TEXT(", "));
		}

		// The getter class that takes the subsystem, as the editor's per-node-class menus offer it.
		UEdGraphNode* AddSubsystemNode(const FCreateContext& Context, const FString& Reference, EReferenceVerb Verb, const FString& Spelling)
		{
			UClass* Class = ResolveOwnerReference(Spelling, Context.OutError);
			if (!Class)
			{
				return nullptr;
			}
			const TArray<UClass*> Getters = SubsystemGetterClasses(Verb == EReferenceVerb::PcSubsystem);
			UClass* const* NodeClass = Getters.FindByPredicate([Class](const UClass* Getter) { return Getter->GetDefaultObject<UK2Node_GetSubsystem>()->CanGetSubsystem(Class); });
			if (!NodeClass)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" needs a subsystem class derived from one of %s; %s derives from none of them."), *Reference,
					*SupportedSubsystemBases(Getters), *Class->GetName());
				return nullptr;
			}
			return SpawnConfigured(Context, *NodeClass,
				[Class](UEdGraphNode* NewNode)
				{
					CastChecked<UK2Node_GetSubsystem>(NewNode)->Initialize(Class);
				});
		}

		UEdGraphNode* AddCastNode(const FCreateContext& Context, EReferenceVerb Verb, const FString& Spelling)
		{
			FString ClassError;
			if (UClass* TargetType = ResolveOwnerReference(Spelling, ClassError))
			{
				// No menu-permission gate: a cast to any class is structurally valid, and content holds casts the palette filters reject.
				UClass* NodeClass = Verb == EReferenceVerb::CastClass ? UK2Node_ClassDynamicCast::StaticClass() : UK2Node_DynamicCast::StaticClass();
				return SpawnConfigured(Context, NodeClass,
					[TargetType](UEdGraphNode* NewNode)
					{
						CastChecked<UK2Node_DynamicCast>(NewNode)->TargetType = TargetType;
					});
			}
			if (Verb == EReferenceVerb::CastClass)
			{
				Context.OutError = ClassError;
				return nullptr;
			}
			FString EnumError;
			if (UEnum* Enum = Cast<UEnum>(ResolveTypeReference(Spelling, *UEnum::StaticClass(), EnumError)))
			{
				// Always the safe variant: the unsafe one exists only as a compiler intermediate.
				return SpawnConfigured(Context, UK2Node_CastByteToEnum::StaticClass(),
					[Enum](UEdGraphNode* NewNode)
					{
						UK2Node_CastByteToEnum* CastNode = CastChecked<UK2Node_CastByteToEnum>(NewNode);
						CastNode->Enum = Enum;
						CastNode->bSafe = true;
					});
			}
			Context.OutError = FString::Printf(TEXT("\"cast %s\" takes a class or an enum; it names neither. %s %s"),
				*Spelling, *ClassError, *EnumError);
			return nullptr;
		}

		UEdGraphNode* RefuseExistingEventNode(const FCreateContext& Context, const UEdGraphNode& Existing, const FString& Reference)
		{
			Context.OutError = FString::Printf(TEXT("\"%s\" is already implemented in graph \"%s\"; a Blueprint holds one node per event."),
				*Reference, *GetNameSafe(Existing.GetGraph()));
			return nullptr;
		}

		/**
		 * One node per event identity per Blueprint: an event spawner returns the existing node wherever it lives, which
		 * is an error here. A disabled placeholder node (the ghost BeginPlay of a new actor Blueprint) is the exception;
		 * the spawner removes it and spawns a real node at Location, so the result is new.
		 */
		UEdGraphNode* InvokeEventSpawner(const FCreateContext& Context, const UBlueprintNodeSpawner& Spawner,
			const IBlueprintNodeBinder::FBindingSet& Bindings, const FString& Reference)
		{
			TSet<const UEdGraphNode*> ExistingNodes;
			ExistingNodes.Append(Context.Graph.Nodes);
			UEdGraphNode* Result = Spawner.Invoke(&Context.Graph, Bindings, Context.Location);
			if (!Result)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" could not be created in \"%s\"."), *Reference, *Context.Graph.GetName());
				return nullptr;
			}
			if (Result->GetGraph() != &Context.Graph || ExistingNodes.Contains(Result))
			{
				return RefuseExistingEventNode(Context, *Result, Reference);
			}
			return FinishSpawn(Result);
		}

		UClass* EventOwnerScope(const FCreateContext& Context, const FString& Owner, FString& OutError)
		{
			if (Owner != SelfOwner)
			{
				return ResolveOwnerReference(Owner, OutError);
			}
			UClass* Scope = SelfScope(Context.Blueprint);
			if (!Scope)
			{
				OutError = TEXT("The Blueprint has no skeleton class.");
			}
			return Scope;
		}

		/** An object property's bound event (a component's, a widget's) is spelled self.<Property>.<Delegate>. The property is any one
		 *  the editor's bound event spawner binds. */
		UEdGraphNode* AddBoundEventNode(const FCreateContext& Context, const FString& Reference, const FString& PropertyName, const FString& DelegateName)
		{
			UClass* Scope = SelfScope(Context.Blueprint);
			FObjectProperty* BoundProperty = Scope ? FindFProperty<FObjectProperty>(Scope, FName(*PropertyName)) : nullptr;
			if (!BoundProperty || !BoundProperty->PropertyClass)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names no function, event dispatcher, variable or macro on self, and \"%s\" is not an object property that could own a bound event."),
					*Reference, *PropertyName);
				return nullptr;
			}
			FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(BoundProperty->PropertyClass, FName(*DelegateName));
			if (!DelegateProperty)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names no event dispatcher \"%s\" on %s."),
					*Reference, *DelegateName, *BoundProperty->PropertyClass->GetPathName());
				return nullptr;
			}
			if (!RequireEventGraph(Context, Reference))
			{
				return nullptr;
			}
			UBlueprintBoundEventNodeSpawner* Spawner = UBlueprintBoundEventNodeSpawner::Create(UK2Node_ComponentBoundEvent::StaticClass(), DelegateProperty);
			if (!Spawner->IsBindingCompatible(BoundProperty))
			{
				Context.OutError = FString::Printf(TEXT("\"%s\": the editor does not bind %s's event dispatcher \"%s\" to \"%s\"."),
					*Reference, *BoundProperty->PropertyClass->GetName(), *DelegateName, *PropertyName);
				return nullptr;
			}
			IBlueprintNodeBinder::FBindingSet Bindings;
			Bindings.Add(BoundProperty);
			return InvokeEventSpawner(Context, *Spawner, Bindings, Reference);
		}

		/** A widget animation event comes from the action the palette registers for the Widget Blueprint's animation and event; only a user
		 *  tag, which the details panel sets, is applied after. */
		UEdGraphNode* AddWidgetAnimationEventNode(const FCreateContext& Context, const FString& Identity, const FString& Body)
		{
			FWidgetAnimationEventFields Wanted;
			if (!ParseWidgetAnimationEventIdentity(Body, Wanted, Context.OutError))
			{
				return nullptr;
			}
			UClass* NodeClass = WidgetAnimationEventClass();
			if (!NodeClass)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" needs the UMGEditor module, which is not loaded."), *Identity);
				return nullptr;
			}
			if (!RequireEventGraph(Context, Identity) || !RequireCompatibleGraph(Context, Identity, *NodeClass))
			{
				return nullptr;
			}
			// Unlike other entry points, the palette places this event as often as it is used and each node binds and fires, so an existing one is no refusal.
			UBlueprintNodeSpawner* Offered = nullptr;
			ForEachRegistryAction(Context.Graph, Context.Blueprint,
				[&Offered, &Context, &Wanted, NodeClass](FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)
				{
					if (ActionObject != &Context.Blueprint || NodeSpawner->NodeClass != NodeClass)
					{
						return false;
					}
					const UEdGraphNode* Template = NodeSpawner->GetTemplateNode();
					FWidgetAnimationEventFields Fields;
					if (Template && ReadWidgetAnimationEventFields(*Template, Fields) && Fields.Animation == Wanted.Animation
						&& Fields.Action.Equals(Wanted.Action, ESearchCase::CaseSensitive))
					{
						Offered = NodeSpawner;
					}
					return Offered != nullptr;
				});
			if (!Offered)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\": this Blueprint has no widget animation \"%s\" with a \"%s\" event; each animation of a Widget Blueprint has Started and Finished."),
					*Identity, *Wanted.Animation.ToString(), *Wanted.Action);
				return nullptr;
			}
			UEdGraphNode* Node = InvokeEventSpawner(Context, *Offered, IBlueprintNodeBinder::FBindingSet(), Identity);
			if (Node && !Wanted.UserTag.IsNone())
			{
				FNameProperty* UserTagProperty = FindFProperty<FNameProperty>(NodeClass, TEXT("UserTag"));
				if (!UserTagProperty)
				{
					FBlueprintEditorUtils::RemoveNode(&Context.Blueprint, Node, /*bDontRecompile*/ true);
					Context.OutError = FString::Printf(TEXT("\"%s\": %s has no user tag to set."), *Identity, *NodeClass->GetName());
					return nullptr;
				}
				Node->Modify();
				UserTagProperty->SetPropertyValue_InContainer(Node, Wanted.UserTag);
			}
			return Node;
		}

		// A node kind that names itself: the library applies the event-graph and one-per-identity rules, the node canonicalizes and configures itself.
		UEdGraphNode* AddFamilyEventNode(const FCreateContext& Context, const FString& Identity, const FEntryFamily& Family, const FString& Body)
		{
			const UClass* NodeClass = Family.NodeClass;
			const IK2Node_EventNodeInterface* Defaults = Cast<IK2Node_EventNodeInterface>(NodeClass->GetDefaultObject());
			if (!Defaults || !RequireEventGraph(Context, Identity) || !RequireCompatibleGraph(Context, Identity, *NodeClass))
			{
				return nullptr;
			}
			const FString Canonical = Defaults->CanonicalizeReferenceIdentity(Body, Context.OutError);
			if (Canonical.IsEmpty())
			{
				if (Context.OutError.IsEmpty())
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names nothing %s can create."), *Identity, *NodeClass->GetName());
				}
				return nullptr;
			}
			/** One per identity per Blueprint, like every other entry point, except a key event: the editor places any number of
			 *  events for one key and binds each of them. */
			TArray<UK2Node*> AllNodes;
			if (!NodeClass->IsChildOf<UK2Node_InputKey>())
			{
				FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node>(&Context.Blueprint, AllNodes);
			}
			for (const UK2Node* Existing : AllNodes)
			{
				const IK2Node_EventNodeInterface* Named = Existing->GetClass() == NodeClass ? Cast<IK2Node_EventNodeInterface>(Existing) : nullptr;
				if (Named && Named->GetReferenceIdentity().Equals(Canonical, ESearchCase::IgnoreCase))
				{
					return RefuseExistingEventNode(Context, *Existing, Identity);
				}
			}
			const TSharedRef<FString> ConfigureError = MakeShared<FString>();
			const TSharedRef<bool> bConfigured = MakeShared<bool>(true);
			UEdGraphNode* Node = SpawnConfigured(Context, const_cast<UClass*>(NodeClass),
				[Canonical, ConfigureError, bConfigured](UEdGraphNode* NewNode)
				{
					IK2Node_EventNodeInterface* Named = Cast<IK2Node_EventNodeInterface>(NewNode);
					if (!Named || !Named->InitializeFromReferenceIdentity(Canonical, *ConfigureError))
					{
						*bConfigured = false;
					}
				});
			if (Node && !*bConfigured)
			{
				// A node its own class could not configure would sit in the graph blank and read back as nothing.
				FBlueprintEditorUtils::RemoveNode(&Context.Blueprint, Node, /*bDontRecompile*/ true);
				Node = nullptr;
			}
			if (!Node && Context.OutError.IsEmpty())
			{
				Context.OutError = ConfigureError->IsEmpty()
					? FString::Printf(TEXT("\"%s\" could not be configured on a %s."), *Identity, *NodeClass->GetName()) : *ConfigureError;
			}
			return Node;
		}

		// A node kind that is no entry point and names itself: the node canonicalizes and configures itself, the library applies the placement gates.
		UEdGraphNode* AddNamedNode(const FCreateContext& Context, const FString& Reference, const FEntryFamily& Family, const FString& Body)
		{
			const UClass* NodeClass = Family.NodeClass;
			const IK2Node_ReferenceIdentityInterface* Defaults = Cast<IK2Node_ReferenceIdentityInterface>(NodeClass->GetDefaultObject());
			if (!Defaults || !RequireCompatibleGraph(Context, Reference, *NodeClass))
			{
				return nullptr;
			}
			const FString Canonical = Defaults->CanonicalizeReferenceIdentity(Body, Context.OutError);
			if (Canonical.IsEmpty())
			{
				if (Context.OutError.IsEmpty())
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names nothing %s can create."), *Reference, *NodeClass->GetName());
				}
				return nullptr;
			}
			const TSharedRef<FString> ConfigureError = MakeShared<FString>();
			const TSharedRef<bool> bConfigured = MakeShared<bool>(true);
			UEdGraphNode* Node = SpawnConfigured(Context, const_cast<UClass*>(NodeClass),
				[Canonical, ConfigureError, bConfigured](UEdGraphNode* NewNode)
				{
					IK2Node_ReferenceIdentityInterface* Named = Cast<IK2Node_ReferenceIdentityInterface>(NewNode);
					if (!Named || !Named->InitializeFromReferenceIdentity(Canonical, *ConfigureError))
					{
						*bConfigured = false;
					}
				});
			if (Node && !*bConfigured)
			{
				FBlueprintEditorUtils::RemoveNode(&Context.Blueprint, Node, /*bDontRecompile*/ true);
				Node = nullptr;
			}
			if (!Node && Context.OutError.IsEmpty())
			{
				Context.OutError = ConfigureError->IsEmpty()
					? FString::Printf(TEXT("\"%s\" could not be configured on a %s."), *Reference, *NodeClass->GetName()) : *ConfigureError;
			}
			return Node;
		}

		enum class EEntryFamily : uint8
		{
			None,
			Custom,
			Signature,
			WidgetAnimation,
			Family,
		};

		// Which entry spelling Body starts with; a member reference to a function is told apart by resolution instead.
		EEntryFamily ClassifyEntryBody(const FString& Body, const FEntryFamily*& OutFamily)
		{
			OutFamily = nullptr;
			for (const FBuiltInEntryPrefix& BuiltIn : BuiltInEntryPrefixes())
			{
				if (Body.StartsWith(BuiltIn.Prefix, ESearchCase::CaseSensitive))
				{
					switch (BuiltIn.Kind)
					{
					case EBuiltInEntry::Custom:
						return EEntryFamily::Custom;
					case EBuiltInEntry::WidgetAnimation:
						return EEntryFamily::WidgetAnimation;
					default:
						return EEntryFamily::Signature;
					}
				}
			}
			OutFamily = FindEntryFamilyForBody(Body);
			return OutFamily ? EEntryFamily::Family : EEntryFamily::None;
		}

		// A name the kismet namespace rejects refuses instead of silently renaming, since the name is the event's address.
		UEdGraphNode* AddCustomEventNode(const FCreateContext& Context, const FString& Reference, const FString& EventName)
		{
			if (!RequireEventGraph(Context, Reference) || !RequireCompatibleGraph(Context, Reference, *UK2Node_CustomEvent::StaticClass())
				|| !CheckNameLength(EventName, Context.OutError))
			{
				return nullptr;
			}
			if (!EventName.IsEmpty())
			{
				FKismetNameValidator NameValidator(&Context.Blueprint);
				if (NameValidator.IsValid(EventName) != EValidatorResult::Ok)
				{
					Context.OutError = FString::Printf(
						TEXT("\"%s\": \"%s\" is already a function, variable or event on this Blueprint, or is not a valid name."), *Reference, *EventName);
					return nullptr;
				}
			}
			UK2Node_CustomEvent* NewNode = NewObject<UK2Node_CustomEvent>(&Context.Graph);
			NewNode->CreateNewGuid();
			NewNode->CustomFunctionName = EventName.IsEmpty() ? FBlueprintEditorUtils::FindUniqueCustomEventName(&Context.Blueprint) : FName(*EventName);
			NewNode->bIsEditable = true;
			NewNode->SetFlags(RF_Transactional);
			NewNode->AllocateDefaultPins();
			NewNode->PostPlacedNewNode();
			NewNode->NodePosX = FMath::RoundToInt(Context.Location.X);
			NewNode->NodePosY = FMath::RoundToInt(Context.Location.Y);
			Context.Graph.Modify();
			Context.Graph.AddNode(NewNode, /*bFromUI*/ true, /*bSelectNewNode*/ false);
			return FinishSpawn(NewNode);
		}

		// An event handler keeps its own function name while its pins come from the borrowed function or dispatcher: Signature|<Owner.Member>|<Name>.
		UEdGraphNode* AddSignatureEventNode(const FCreateContext& Context, const FString& Identity, const FString& Body)
		{
			if (!RequireEventGraph(Context, Identity))
			{
				return nullptr;
			}
			// Either part may hold a '|', so each one is tried and the split whose Owner.Member resolves to a function wins.
			struct FSignatureSplit
			{
				UFunction* Function;
				const FMulticastDelegateProperty* Dispatcher;
				FString Spelling;
				FString EventName;
			};
			const FString Rest = Body.Mid(FCString::Strlen(SignatureEventPrefix));
			TArray<FSignatureSplit> Splits;
			FString MissHint;
			for (int32 BarIndex = 1; BarIndex < Rest.Len() - 1; ++BarIndex)
			{
				FString Owner, Member, ScopeError, SplitError;
				if (Rest[BarIndex] != PartSeparatorChar || !SplitMemberReference(Rest.Left(BarIndex), Owner, Member, SplitError))
				{
					continue;
				}
				UClass* Scope = EventOwnerScope(Context, Owner, ScopeError);
				FString Ambiguity;
				UFunction* Function = Scope ? FindMemberFunctionExact(Scope, Member, Ambiguity) : nullptr;
				// A function wins over a dispatcher of the same spelling, as it does for a plain reference.
				const FMulticastDelegateProperty* Dispatcher = nullptr;
				if (Scope && !Function && Ambiguity.IsEmpty())
				{
					Dispatcher = CastField<FMulticastDelegateProperty>(FindMemberPropertyExact(Scope, Member, Ambiguity));
					Function = Dispatcher ? Dispatcher->SignatureFunction.Get() : nullptr;
				}
				if (Function)
				{
					Splits.Add({ Function, Dispatcher, Rest.Left(BarIndex), Rest.Mid(BarIndex + 1) });
				}
				else if (MissHint.IsEmpty())
				{
					MissHint = Scope ? Ambiguity : ScopeError;
					if (Scope && MissHint.IsEmpty())
					{
						FindMemberFunction(Scope, Member, MissHint);
					}
				}
			}
			if (Splits.Num() != 1)
			{
				if (Splits.IsEmpty())
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names no event handler: no \"%s\" splits it into a function reference (Owner%sMember) and an event name. Spell %s<Owner%sMember>%s<EventName>. %s"),
						*Identity, PartSeparator, MemberSeparator, SignatureEventPrefix, MemberSeparator, PartSeparator, *MissHint);
				}
				else
				{
					TArray<FString> Readings;
					for (const FSignatureSplit& Split : Splits)
					{
						Readings.Add(FString::Printf(TEXT("%s with the event named %s"), *Split.Spelling, *Split.EventName));
					}
					Context.OutError = FString::Printf(TEXT("\"%s\" can be read more than one way (%s); rename the event or the function so that only one split names a function."),
						*Identity, *FString::Join(Readings, TEXT("; ")));
				}
				return nullptr;
			}
			UFunction* Function = Splits[0].Function;
			const FMulticastDelegateProperty* Dispatcher = Splits[0].Dispatcher;
			const FString& Spelling = Splits[0].Spelling;
			const FString& EventName = Splits[0].EventName;
			const UClass& EventClass = Dispatcher ? *UK2Node_CustomEvent::StaticClass() : *UK2Node_Event::StaticClass();
			if (!RequireCompatibleGraph(Context, Identity, EventClass) || !CheckNameLength(EventName, Context.OutError))
			{
				return nullptr;
			}
			if (Dispatcher)
			{
				// A handler is only made for a dispatcher of the Blueprint's own class chain that the editor lets Blueprints add to.
				const UClass* DispatcherOwner = Dispatcher->GetOwnerClass();
				if (!DispatcherOwner || !OwnerIsSelf(*DispatcherOwner, &Context.Blueprint))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": %s is not an event dispatcher of this Blueprint's class chain. Its handler can be written as a custom event, \"%s\"."),
						*Identity, *Spelling, *EntrySpelling(CustomEventPrefix + EventName));
					return nullptr;
				}
				if (!RequireMemberOperation(Context, Identity, *Dispatcher, *MemberAccessScope(*DispatcherOwner, Context.Blueprint), EReferenceVerb::Add))
				{
					return nullptr;
				}
			}
			// An event returns nothing: the compiler refuses any non-const output parameter, the return value included.
			for (TFieldIterator<FProperty> ParamIt(Function); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm); ++ParamIt)
			{
				if (ParamIt->HasAllPropertyFlags(CPF_OutParm) && !ParamIt->HasAnyPropertyFlags(CPF_ConstParm))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": \"%s\" has an output (\"%s\"), and an event cannot return values."),
						*Identity, *Spelling, *ParamIt->GetName());
					return nullptr;
				}
			}
			const FName WantedName(*EventName);
			TArray<UK2Node_Event*> ExistingEvents;
			FBlueprintEditorUtils::GetAllNodesOfClass(&Context.Blueprint, ExistingEvents);
			// GetFunctionName covers override events, whose name lives in the member reference rather than CustomFunctionName.
			for (const UK2Node_Event* Existing : ExistingEvents)
			{
				if (Existing->GetFunctionName() == WantedName)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": a %s node already carries the name \"%s\" in graph \"%s\"; a Blueprint holds one node per event name."),
						*Identity, *Existing->GetClass()->GetName(), *EventName, *GetNameSafe(Existing->GetGraph()));
					return nullptr;
				}
			}
			// The registry walk skips a Blueprint without a generated class, so a registered handler would go unfound and come out as a plain event.
			if (!Dispatcher && !Context.Blueprint.GeneratedClass)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\": Blueprint %s has no generated class, so graph %s has no node palette. Compile the Blueprint first."),
					*Identity, *Context.Blueprint.GetName(), *Context.Graph.GetName());
				return nullptr;
			}
			// A registered handler (a gameplay cue, say) names itself the way its registration does, which the kismet name rules would refuse.
			bool bFiltered = false;
			UBlueprintNodeSpawner* RegisteredSpawner = Dispatcher ? nullptr : FindSignatureEventSpawner(Context.Graph, Context.Blueprint, Function, EventName, bFiltered);
			if (RegisteredSpawner)
			{
				return InvokeEventSpawner(Context, *RegisteredSpawner, IBlueprintNodeBinder::FBindingSet(), Identity);
			}
			// A registration owns this name and signature; making a plain event instead would come back as another class.
			if (bFiltered)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" cannot be placed in graph \"%s\": this kind of handler is not allowed there."), *Identity, *Context.Graph.GetName());
				return nullptr;
			}
			// Otherwise the handler is a plain event of this Blueprint, so its name must be free the way a custom event's is.
			FKismetNameValidator NameValidator(&Context.Blueprint);
			if (NameValidator.IsValid(EventName) != EValidatorResult::Ok)
			{
				Context.OutError = FString::Printf(
					TEXT("\"%s\": \"%s\" is already a function, variable or event on this Blueprint, or is not a valid name."), *Identity, *EventName);
				return nullptr;
			}
			if (Dispatcher)
			{
				// The editor's own way to handle a dispatcher: a custom event carrying its parameters.
				return FinishSpawn(UK2Node_CustomEvent::CreateFromFunction(Context.Location, &Context.Graph, EventName, Function, /*bSelectNewNode*/ false));
			}
			return SpawnConfigured(Context, UK2Node_Event::StaticClass(),
				[Function, WantedName](UEdGraphNode* NewNode)
				{
					UK2Node_Event* EventNode = CastChecked<UK2Node_Event>(NewNode);
					// Not an override: the node's own name is the event's, not the function's.
					EventNode->EventReference.SetFromField<UFunction>(Function, /*bIsConsideredSelfContext*/ false);
					EventNode->CustomFunctionName = WantedName;
					EventNode->bOverrideFunction = false;
				});
		}

		UEdGraphNode* AddParentFunctionCallNode(const FCreateContext& Context, const FString& Member)
		{
			UFunction* ParentFunction = Context.Blueprint.ParentClass ? FindMemberFunction(Context.Blueprint.ParentClass, Member, Context.OutError) : nullptr;
			if (!ParentFunction)
			{
				if (Context.OutError.IsEmpty())
				{
					Context.OutError = FString::Printf(TEXT("\"parent.%s\": %s has no parent class."), *Member, *Context.Blueprint.GetName());
				}
				return nullptr;
			}
			return SpawnConfigured(Context, UK2Node_CallParentFunction::StaticClass(),
				[ParentFunction](UEdGraphNode* NewNode)
				{
					CastChecked<UK2Node_CallParentFunction>(NewNode)->SetFromFunction(ParentFunction);
				});
		}

		// Places the event node for Declaration, the root of its override chain; the caller has judged that it is an event this Blueprint can own.
		UEdGraphNode* AddEventOverrideNode(const FCreateContext& Context, const FString& Reference, UFunction* Declaration)
		{
			if (!RequireEventGraph(Context, Reference))
			{
				return nullptr;
			}
			// A borrowed signature already owned by a handler cannot also create an event entry.
			TArray<UK2Node_Event*> EventNodes;
			FBlueprintEditorUtils::GetAllNodesOfClass(&Context.Blueprint, EventNodes);
			for (const UK2Node_Event* Existing : EventNodes)
			{
				if (Existing->bOverrideFunction || Existing->CustomFunctionName == NAME_None || Existing->CustomFunctionName == Declaration->GetFName())
				{
					continue;
				}
				const UFunction* Borrowed = Existing->FindEventSignatureFunction();
				while (Borrowed && Borrowed->GetSuperFunction())
				{
					Borrowed = Borrowed->GetSuperFunction();
				}
				if (Borrowed == Declaration)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": the handler \"%s\" already borrows this function's signature; edit that handler instead."),
						*Reference, *Existing->CustomFunctionName.ToString());
					return nullptr;
				}
			}
			UBlueprintNodeSpawner* Spawner = UBlueprintEventNodeSpawner::Create(Declaration);
			return InvokeEventSpawner(Context, *Spawner, IBlueprintNodeBinder::FBindingSet(), Reference);
		}

		UEdGraphNode* RefuseEntryPointReference(const FCreateContext& Context, const FString& Reference, const FString& Identity)
		{
			Context.OutError = FString::Printf(TEXT("\"%s\" is an entry point; create it with %s(\"%s\")"), *Reference, *CreateEntryPointName(), *EntrySpelling(Identity));
			return nullptr;
		}

		bool IsEntryPointBody(const FString& Body)
		{
			const FEntryFamily* UnusedFamily = nullptr;
			return ClassifyEntryBody(Body, UnusedFamily) != EEntryFamily::None;
		}

		// A plain reference is a call for a function or dispatcher and a read for a variable; the verbs ask for writes, delegate edits and message calls.
		UEdGraphNode* AddMemberReferenceNode(const FCreateContext& Context, const FString& Reference, EReferenceVerb Verb, const FString& Body)
		{
			FString Owner, Member, SplitError;
			if (!SplitMemberReference(Body, Owner, Member, SplitError))
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" is not a reference. Spell Owner.Member, self.Member, local.Name or a verb followed by one of those."), *Reference);
				return nullptr;
			}
			if (!CheckNameLength(Member, Context.OutError))
			{
				return nullptr;
			}
			if (Owner == LocalOwner)
			{
				if (Verb != EReferenceVerb::None && Verb != EReferenceVerb::Set)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" is a local variable; the verb \"%s\" does not apply. It takes a plain read or \"set\"."),
						*Reference, VerbWord(Verb));
					return nullptr;
				}
				UEdGraphNode* Node = AddLocalVariableNode(Context, Verb == EReferenceVerb::Set, Member);
				if (!Node)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names no local variable%s of this function. Locals here: %s"),
						*Reference, Verb == EReferenceVerb::Set ? TEXT("") : TEXT(" (or, for a read, parameter)"), *LocalNamesText(Context.Graph));
				}
				return Node;
			}

			UClass* Scope = nullptr;
			const UBlueprint* MacroSource = nullptr;
			if (Owner == SelfOwner)
			{
				Scope = SelfScope(Context.Blueprint);
				MacroSource = &Context.Blueprint;
				if (!Scope)
				{
					Context.OutError = TEXT("The Blueprint has no skeleton class.");
					return nullptr;
				}
			}
			else
			{
				FString ClassError;
				Scope = ResolveOwnerReference(Owner, ClassError);
				if (Scope)
				{
					MacroSource = Cast<UBlueprint>(Scope->ClassGeneratedBy);
				}
				else
				{
					// A macro library generates no class; the asset itself resolves its macros.
					MacroSource = ResolveOwnerBlueprint(Owner);
					if (!MacroSource)
					{
						Context.OutError = ClassError;
						return nullptr;
					}
				}
			}
			// A function or variable added to another Blueprint is in its skeleton class until that Blueprint compiles, which is where the menu finds it.
			if (Scope && Owner != SelfOwner)
			{
				const UBlueprint* OwnerBlueprint = Cast<UBlueprint>(Scope->ClassGeneratedBy);
				FString Unused;
				if (OwnerBlueprint && OwnerBlueprint->SkeletonGeneratedClass && !FindMemberFunctionExact(Scope, Member, Unused) && !FindMemberPropertyExact(Scope, Member, Unused))
				{
					Scope = OwnerBlueprint->SkeletonGeneratedClass;
				}
			}
			const bool bExplicitTarget = Owner != SelfOwner;
			// FNAME_Find: a name no macro, property or event has is not added to the name table by looking it up.
			const FName MemberName(*Member, FNAME_Find);
			FString Ambiguity;
			const FProperty* MemberProperty = Scope ? FindMemberPropertyExact(Scope, Member, Ambiguity) : nullptr;
			if (!Ambiguity.IsEmpty())
			{
				Context.OutError = Ambiguity;
				return nullptr;
			}
			const FMulticastDelegateProperty* Dispatcher = CastField<FMulticastDelegateProperty>(MemberProperty);
			const FString ScopeText = Scope ? GetTypeReference(*AuthoritativeOrSelf(Scope)) : Owner;

			switch (Verb)
			{
			case EReferenceVerb::None:
			{
				if (Scope)
				{
					auto CallFunction = [&Context, &Reference, &Body](UFunction* Function) -> UEdGraphNode*
					{
						if (Function->HasAnyFunctionFlags(FUNC_BlueprintCallable))
						{
							return AddMemberFunctionCallNode(Context, Function);
						}
						if (CanImplementFunction(Context.Blueprint, *Function))
						{
							Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not BlueprintCallable; it can be implemented, with %s(\"%s\")."),
								*Reference, *CreateEntryPointName(), *EntrySpelling(Body));
							return nullptr;
						}
						Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not BlueprintCallable."), *Reference);
						return nullptr;
					};
					// Exact names win outright, in kind order, so a function's display spelling can never capture a variable that shares it.
					if (UFunction* Exact = FindMemberFunctionExact(Scope, Member, Ambiguity))
					{
						return CallFunction(Exact);
					}
					if (!Ambiguity.IsEmpty())
					{
						Context.OutError = Ambiguity;
						return nullptr;
					}
					if (Dispatcher)
					{
						return RequireMemberOperation(Context, Reference, *Dispatcher, *Scope, EReferenceVerb::None)
							? AddMemberDelegateNode(Context, UK2Node_CallDelegate::StaticClass(), Dispatcher) : nullptr;
					}
					if (MemberProperty)
					{
						return RequireMemberOperation(Context, Reference, *MemberProperty, *Scope, EReferenceVerb::None)
							? AddMemberVariableNode(Context, /*bSet*/ false, MemberProperty, nullptr, bExplicitTarget) : nullptr;
					}
					// Sparse class data reads like a class member, the way K2 resolves member references.
					if (const FProperty* Property = FindMemberPropertyExact(Scope->GetSparseClassDataStruct(), Member, Ambiguity))
					{
						return RequireMemberOperation(Context, Reference, *Property, *Scope, EReferenceVerb::None)
							? AddMemberVariableNode(Context, /*bSet*/ false, Property, Scope, /*bExplicitTarget*/ false) : nullptr;
					}
					// Nothing matched exactly, so this only words the miss, naming the reference a display spelling stands for.
					FString FunctionError;
					FindMemberFunction(Scope, Member, FunctionError);
					// Functions shadow macros, so an own macro named like a member never wins.
					if (UEdGraph* MacroGraph = FindMacroGraph(MacroSource, MemberName))
					{
						return AddMacroInstanceNode(Context, MacroGraph);
					}
					int32 LastDot = INDEX_NONE;
					if (Owner == SelfOwner && Member.FindLastChar(MemberSeparatorChar, LastDot) && LastDot > 0 && LastDot < Member.Len() - 1
						&& FindFProperty<FObjectProperty>(Scope, FName(*Member.Left(LastDot), FNAME_Find)))
					{
						return RefuseEntryPointReference(Context, Reference, Body);
					}
					Context.OutError = FString::Printf(TEXT("%s Variables include: %s. Event dispatchers include: %s."),
						*FunctionError, *PropertyCandidatesText(Scope, false, Context.Blueprint), *PropertyCandidatesText(Scope, true, Context.Blueprint));
					return nullptr;
				}
				if (UEdGraph* MacroGraph = FindMacroGraph(MacroSource, MemberName))
				{
					return AddMacroInstanceNode(Context, MacroGraph);
				}
				Context.OutError = FString::Printf(TEXT("\"%s\" names no macro on %s."), *Reference, *ScopeText);
				return nullptr;
			}
			case EReferenceVerb::Message:
			{
				FString FunctionError;
				UFunction* Function = Scope ? FindMemberFunction(Scope, Member, FunctionError) : nullptr;
				if (!Function)
				{
					Context.OutError = !FunctionError.IsEmpty() ? FunctionError
						: FString::Printf(TEXT("\"%s\" names no function on %s."), *Reference, *ScopeText);
					return nullptr;
				}
				if (!Function->GetOwnerClass() || !Function->GetOwnerClass()->HasAnyClassFlags(CLASS_Interface))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not an interface member; call it with a plain reference."), *Reference);
					return nullptr;
				}
				// The editor's own gates: only callable functions message, and an interface can opt out.
				if (!Function->HasAnyFunctionFlags(FUNC_BlueprintCallable))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not BlueprintCallable."), *Reference);
					return nullptr;
				}
				if (Function->GetOwnerClass()->GetBoolMetaData(FBlueprintMetadata::MD_CannotGenerateMessageNodes))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names an interface that does not allow message calls."), *Reference);
					return nullptr;
				}
				return AddMemberFunctionCallNode(Context, Function, UK2Node_Message::StaticClass());
			}
			case EReferenceVerb::Set:
			{
				if (Dispatcher)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" is an event dispatcher; it takes add, remove or clear, not set."), *Reference);
					return nullptr;
				}
				const FProperty* Property = MemberProperty;
				if (!Property)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": the verb \"set\" needs a variable, and %s has none named \"%s\". Variables include: %s."),
						*Reference, *ScopeText, *Member, Scope ? *PropertyCandidatesText(Scope, false, Context.Blueprint) : TEXT(""));
					return nullptr;
				}
				check(Scope);
				return RequireMemberOperation(Context, Reference, *Property, *Scope, EReferenceVerb::Set)
					? AddMemberVariableNode(Context, /*bSet*/ true, Property, nullptr, bExplicitTarget) : nullptr;
			}
			case EReferenceVerb::Add:
			case EReferenceVerb::Remove:
			case EReferenceVerb::Clear:
			{
				if (!Dispatcher)
				{
					Context.OutError = FString::Printf(TEXT("\"%s\": the verb \"%s\" needs an event dispatcher, and %s has none named \"%s\"."),
						*Reference, VerbWord(Verb), *ScopeText, *Member);
					return nullptr;
				}
				TSubclassOf<UK2Node_BaseMCDelegate> NodeClass = UK2Node_ClearDelegate::StaticClass();
				if (Verb == EReferenceVerb::Add)
				{
					NodeClass = UK2Node_AddDelegate::StaticClass();
				}
				else if (Verb == EReferenceVerb::Remove)
				{
					NodeClass = UK2Node_RemoveDelegate::StaticClass();
				}
				check(Scope);
				return RequireMemberOperation(Context, Reference, *Dispatcher, *Scope, Verb)
					? AddMemberDelegateNode(Context, NodeClass, Dispatcher) : nullptr;
			}
			default:
				break;
			}
			Context.OutError = FString::Printf(TEXT("\"%s\": the verb \"%s\" does not apply to a member reference."), *Reference, VerbWord(Verb));
			return nullptr;
		}

		// Any graph of the Blueprint carrying Name. CreateNewGraph renames a graph that collides with another one, the user's own included.
		UEdGraph* FindGraphNamed(const UBlueprint& Blueprint, FName Name)
		{
			TArray<UEdGraph*> AllGraphs;
			Blueprint.GetAllGraphs(AllGraphs);
			UEdGraph* const* Colliding = AllGraphs.FindByPredicate([Name](const UEdGraph* Graph) { return Graph && Graph->GetFName() == Name; });
			return Colliding ? *Colliding : nullptr;
		}

		UEdGraphNode* RefuseCollidingGraph(const FCreateContext& Context, const UEdGraph& Colliding, const FString& Identity)
		{
			const UBlueprint& Blueprint = Context.Blueprint;
			const TCHAR* Kind = TEXT("other");
			if (Blueprint.MacroGraphs.Contains(&Colliding))
			{
				Kind = TEXT("macro");
			}
			else if (Blueprint.UbergraphPages.Contains(&Colliding))
			{
				Kind = TEXT("event");
			}
			else if (Blueprint.DelegateSignatureGraphs.Contains(&Colliding))
			{
				Kind = TEXT("event dispatcher");
			}
			Context.OutError = FString::Printf(TEXT("\"%s\": a %s graph named \"%s\" already exists in this Blueprint; rename it to implement the override."),
				*Identity, Kind, *Colliding.GetName());
			return nullptr;
		}

		// The custom event node that carries FunctionName, whose entry point is spelled "entry Custom|<Name>".
		const UK2Node_CustomEvent* FindCustomEventNamed(UBlueprint& Blueprint, FName FunctionName)
		{
			TArray<UK2Node_CustomEvent*> CustomEvents;
			FBlueprintEditorUtils::GetAllNodesOfClass(&Blueprint, CustomEvents);
			for (const UK2Node_CustomEvent* CustomEvent : CustomEvents)
			{
				if (CustomEvent->CustomFunctionName == FunctionName)
				{
					return CustomEvent;
				}
			}
			return nullptr;
		}

		UEdGraphNode* RefuseExistingCustomEvent(const FCreateContext& Context, const UK2Node_CustomEvent& Existing, const FString& Identity)
		{
			Context.OutError = FString::Printf(TEXT("\"%s\" names the custom event that already exists in graph \"%s\"; it is spelled \"%s\"."),
				*Identity, *GetNameSafe(Existing.GetGraph()), *EntrySpelling(CustomEventPrefix + Existing.CustomFunctionName.ToString()));
			return nullptr;
		}

		// A callable function has a call node; entry points implement the functions that are not.
		FString CallHint(const UFunction& Function, const FString& Body)
		{
			return Function.HasAnyFunctionFlags(FUNC_BlueprintCallable)
				? FString::Printf(TEXT(" \"%s\" is BlueprintCallable; create the call with %s(\"%s\")."), *Body, *CreateNodeFromReferenceName(), *Body)
				: FString();
		}

		UEdGraphNode* RefuseExistingGraph(const FCreateContext& Context, const UEdGraph& Existing, const FString& Identity)
		{
			Context.OutError = FString::Printf(TEXT("\"%s\" is already implemented in graph \"%s\"; a Blueprint holds one implementation per function."),
				*Identity, *Existing.GetName());
			return nullptr;
		}

		// Implements an overridable function that cannot be an event, as the editor's override menu does.
		UEdGraphNode* AddOverrideGraphEntryNode(const FCreateContext& Context, const FString& Identity, const FString& Body, const UFunction& Declaration)
		{
			if (!UEdGraphSchema_K2::CanKismetOverrideFunction(&Declaration))
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not overridable on this Blueprint.%s"), *Identity, *CallHint(Declaration, Body));
				return nullptr;
			}
			EOverrideGraphOutcome Outcome = EOverrideGraphOutcome::NotOverridable;
			const UK2Node_Event* ExistingEvent = nullptr;
			UEdGraph* NewGraph = CreateOverrideFunctionGraph(Context.Blueprint, Declaration.GetFName(), Outcome, &ExistingEvent);
			if (Outcome == EOverrideGraphOutcome::ExistsAsEventNode && ExistingEvent)
			{
				return RefuseExistingEventNode(Context, *ExistingEvent, Identity);
			}
			if (Outcome == EOverrideGraphOutcome::Existing && NewGraph)
			{
				return RefuseExistingGraph(Context, *NewGraph, Identity);
			}
			if (!NewGraph)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names a function that is not overridable on this Blueprint.%s"), *Identity, *CallHint(Declaration, Body));
				return nullptr;
			}
			InvalidatePalette(Context.Blueprint);
			TArray<UK2Node_FunctionEntry*> EntryNodes;
			NewGraph->GetNodesOfClass(EntryNodes);
			if (EntryNodes.IsEmpty())
			{
				Context.OutError = FString::Printf(TEXT("The override graph \"%s\" was created without an entry node."), *NewGraph->GetName());
				return nullptr;
			}
			return EntryNodes[0];
		}

		// entry Owner.Member: an inherited or interface function becomes an event node or an override graph, whichever the engine requires.
		UEdGraphNode* AddFunctionEntryPoint(const FCreateContext& Context, const FString& Identity, const FString& Body)
		{
			FString Owner, Member, SplitError;
			if (!SplitMemberReference(Body, Owner, Member, SplitError))
			{
				TArray<FString> Spellings = { EntrySpelling(FString(SelfOwner) + MemberSeparator + TEXT("Function")), EntrySpelling(FString(SelfOwner) + MemberSeparator + TEXT("Component") + MemberSeparator + TEXT("Delegate")) };
				for (const FBuiltInEntryPrefix& BuiltIn : BuiltInEntryPrefixes())
				{
					switch (BuiltIn.Kind)
					{
					case EBuiltInEntry::Signature:
						Spellings.Add(EntrySpelling(FString(BuiltIn.Prefix) + TEXT("Owner") + MemberSeparator + TEXT("Member") + PartSeparator + TEXT("Name")));
						break;
					case EBuiltInEntry::WidgetAnimation:
						Spellings.Add(EntrySpelling(FString(BuiltIn.Prefix) + TEXT("Animation") + PartSeparator + TEXT("Started")));
						break;
					default:
						Spellings.Add(EntrySpelling(FString(BuiltIn.Prefix) + TEXT("Name")));
						break;
					}
				}
				for (const FEntryFamily& Family : EntryFamilies())
				{
					Spellings.Add(EntrySpelling(Family.HasValue() ? Family.Prefix + TEXT("<value>") : Family.Prefix));
				}
				Context.OutError = FString::Printf(TEXT("\"%s\" is not an entry point. Spell one of: %s."), *Identity, *FString::Join(Spellings, TEXT(", ")));
				return nullptr;
			}
			if (!CheckNameLength(Member, Context.OutError))
			{
				return nullptr;
			}
			UClass* Scope = EventOwnerScope(Context, Owner, Context.OutError);
			if (!Scope)
			{
				return nullptr;
			}
			FString Ambiguity;
			UFunction* Function = FindMemberFunctionExact(Scope, Member, Ambiguity);
			if (!Function)
			{
				if (!Ambiguity.IsEmpty())
				{
					Context.OutError = Ambiguity;
					return nullptr;
				}
				int32 LastDot = INDEX_NONE;
				if (Owner == SelfOwner && Member.FindLastChar(MemberSeparatorChar, LastDot) && LastDot > 0 && LastDot < Member.Len() - 1
					&& FindFProperty<FObjectProperty>(Scope, FName(*Member.Left(LastDot), FNAME_Find)))
				{
					return AddBoundEventNode(Context, Identity, Member.Left(LastDot), Member.Mid(LastDot + 1));
				}
				if (Owner == SelfOwner)
				{
					const FName EventName(*Member, FNAME_Find);
					if (const UK2Node_CustomEvent* CustomEvent = EventName.IsNone() ? nullptr : FindCustomEventNamed(Context.Blueprint, EventName))
					{
						return RefuseExistingCustomEvent(Context, *CustomEvent, Identity);
					}
				}
				FString FunctionError;
				FindMemberFunction(Scope, Member, FunctionError);
				Context.OutError = FString::Printf(TEXT("\"%s\" names no function to implement. %s Entry points implement inherited or interface functions; create a new function with %s, or a new custom event with \"%s\"."),
					*Identity, *FunctionError, *AddFunctionGraphName(), *EntrySpelling(CustomEventPrefix + FString(TEXT("<Name>"))));
				return nullptr;
			}
			UFunction* Root = Function;
			while (UFunction* Parent = Root->GetSuperFunction())
			{
				Root = Parent;
			}
			if (Root->GetOwnerClass() && Root->GetOwnerClass()->ClassGeneratedBy == &Context.Blueprint)
			{
				// An interface function this Blueprint implements has a stub of its own in the skeleton.
				if (UFunction* InterfaceFunction = FBlueprintEditorUtils::GetInterfaceFunction(&Context.Blueprint, Root->GetFName()))
				{
					Root = InterfaceFunction;
				}
				else if (const UK2Node_CustomEvent* CustomEvent = FindCustomEventNamed(Context.Blueprint, Root->GetFName()))
				{
					return RefuseExistingCustomEvent(Context, *CustomEvent, Identity);
				}
				else if (const UEdGraph* OwnGraph = FindOwnFunctionGraph(Context.Blueprint, Root->GetFName()))
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names this Blueprint's own function, and its entry node already exists in graph \"%s\". Entry points implement inherited or interface functions."),
						*Identity, *OwnGraph->GetName());
					return nullptr;
				}
				else
				{
					Context.OutError = FString::Printf(TEXT("\"%s\" names a function declared on this Blueprint. Entry points implement inherited or interface functions; create a new function with %s."), *Identity, *AddFunctionGraphName());
					return nullptr;
				}
			}
			const UClass* RootOwner = Root->GetOwnerClass();
			if (!RootOwner || !CanBlueprintOwnEvent(Context.Blueprint, *RootOwner))
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names a function this Blueprint neither inherits nor implements.%s"), *Identity, *CallHint(*Root, Body));
				return nullptr;
			}
			if (const UEdGraph* Existing = FindOwnFunctionGraph(Context.Blueprint, Root->GetFName()))
			{
				return RefuseExistingGraph(Context, *Existing, Identity);
			}
			if (ShouldImplementAsEvent(Context.Blueprint, *Root))
			{
				return AddEventOverrideNode(Context, Identity, Root);
			}
			// An override graph cannot share its name with any other graph of the Blueprint; CreateNewGraph would rename it.
			if (const UEdGraph* Colliding = FindGraphNamed(Context.Blueprint, Root->GetFName()))
			{
				return RefuseCollidingGraph(Context, *Colliding, Identity);
			}
			return AddOverrideGraphEntryNode(Context, Identity, Body, *Root);
		}

		UEdGraphNode* RouteEntryPoint(const FCreateContext& Context, const FString& Identity, const FString& Body)
		{
			if (const FBuiltInNodeKind* Anchor = FindAnchorKindForToken(Body))
			{
				Context.OutError = DeclarationMessage(Identity, *Anchor);
				return nullptr;
			}
			if (Body.StartsWith(NodeTokenMark, ESearchCase::CaseSensitive))
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" is a node, not an entry point; create it with %s."), *Identity, *CreateNodeFromReferenceName());
				return nullptr;
			}
			const FEntryFamily* Family = nullptr;
			switch (ClassifyEntryBody(Body, Family))
			{
			case EEntryFamily::Custom:
				return AddCustomEventNode(Context, Identity, Body.Mid(FCString::Strlen(CustomEventPrefix)));
			case EEntryFamily::Signature:
				return AddSignatureEventNode(Context, Identity, Body);
			case EEntryFamily::WidgetAnimation:
				return AddWidgetAnimationEventNode(Context, Identity, Body);
			case EEntryFamily::Family:
				return AddFamilyEventNode(Context, Identity, *Family, Body);
			default:
				return AddFunctionEntryPoint(Context, Identity, Body);
			}
		}

		UEdGraphNode* AddTokenNode(const FCreateContext& Context, const FString& Token)
		{
			if (const FBuiltInNodeKind* Anchor = FindAnchorKindForToken(Token))
			{
				Context.OutError = DeclarationMessage(Token, *Anchor);
				return nullptr;
			}
			bool bRefusedGraph = false;
			UEdGraphNode* Node = CreateFromToken(Context.Graph, Context.Blueprint, Token, Context.Location, bRefusedGraph);
			if (bRefusedGraph)
			{
				Context.Refusal = ECreateRefusal::Placement;
			}
			if (!Node)
			{
				Context.OutError = FString::Printf(TEXT("\"%s\" names no node, or this kind of node is not allowed in graph \"%s\". Find tokens with %s."), *Token, *Context.Graph.GetName(), *FindNodeReferencesName());
			}
			return Node;
		}

		UEdGraphNode* RouteReference(const FCreateContext& Context, const FString& Reference, EReferenceVerb Verb, const FString& Body)
		{
			if (Verb == EReferenceVerb::Entry || (Verb == EReferenceVerb::None && IsEntryPointBody(Body)))
			{
				return RefuseEntryPointReference(Context, Reference, Body);
			}
			if (Verb == EReferenceVerb::None)
			{
				if (const FEntryFamily* Family = FindNodeFamilyForBody(Body))
				{
					return AddNamedNode(Context, Reference, *Family, Body);
				}
				if (Body.StartsWith(NodeTokenMark, ESearchCase::CaseSensitive))
				{
					return AddTokenNode(Context, Body);
				}
				if (Body.StartsWith(FString(ParentOwner) + MemberSeparator, ESearchCase::CaseSensitive))
				{
					return AddParentFunctionCallNode(Context, Body.Mid(FCString::Strlen(ParentOwner) + 1));
				}
			}
			switch (Verb)
			{
			case EReferenceVerb::Make:
			case EReferenceVerb::Break:
			case EReferenceVerb::SetMembers:
				return AddStructOpNode(Context, Reference, Verb, Body);
			case EReferenceVerb::Cast:
			case EReferenceVerb::CastClass:
				return AddCastNode(Context, Verb, Body);
			case EReferenceVerb::EnumLiteral:
			case EReferenceVerb::EnumCount:
			case EReferenceVerb::ForEach:
				return AddEnumOpNode(Context, Verb, Body);
			case EReferenceVerb::Defaults:
				return AddClassDefaultsNode(Context, Body);
			case EReferenceVerb::Subsystem:
			case EReferenceVerb::PcSubsystem:
				return AddSubsystemNode(Context, Reference, Verb, Body);
			case EReferenceVerb::Switch:
				return AddSwitchTypeNode(Context, Body);
			case EReferenceVerb::Select:
				return AddSelectNode(Context, Body);
			default:
				return AddMemberReferenceNode(Context, Reference, Verb, Body);
			}
		}
	}

	UEdGraph* CreateOverrideFunctionGraph(UBlueprint& Blueprint, FName FunctionName, EOverrideGraphOutcome& OutOutcome, const UK2Node_Event** OutExistingEvent)
	{
		OutOutcome = EOverrideGraphOutcome::NotOverridable;
		FBlueprintEditorUtils::ConformImplementedInterfaces(&Blueprint);

		UFunction* OverrideFunction = nullptr;
		UClass* const OverrideClass = FBlueprintEditorUtils::GetOverrideFunctionClass(&Blueprint, FunctionName, &OverrideFunction);
		if (!OverrideClass || !OverrideFunction)
		{
			return nullptr;
		}
		if (UEdGraph* ExistingGraph = FindObject<UEdGraph>(&Blueprint, *FunctionName.ToString()))
		{
			OutOutcome = EOverrideGraphOutcome::Existing;
			return ExistingGraph;
		}
		// An override may already exist as an event node; the two forms are mutually exclusive for one parent function.
		if (const UK2Node_Event* ExistingEvent = FBlueprintEditorUtils::FindOverrideForFunction(&Blueprint, OverrideClass, FunctionName))
		{
			OutOutcome = EOverrideGraphOutcome::ExistsAsEventNode;
			if (OutExistingEvent)
			{
				*OutExistingEvent = ExistingEvent;
			}
			return nullptr;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("BlueprintEditorLibrary", "CreateOverrideFunctionGraph", "Create Override Function Graph"));
		Blueprint.Modify();
		UEdGraph* const NewGraph = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FunctionName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		// Passing the parent UClass as the signature source is what marks this as an override: terminator nodes inherit the parent's signature and a CallParentFunction node is emitted.
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(&Blueprint, NewGraph, /*bIsUserCreated*/ false, OverrideClass);
		NewGraph->Modify();
		OutOutcome = EOverrideGraphOutcome::Created;
		return NewGraph;
	}

	UEdGraphNode* CreateEntryPointFromIdentity(UEdGraph& Graph, const FString& Identity, FVector2D Location, FString& OutError)
	{
		OutError.Reset();
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		if (!Blueprint)
		{
			OutError = FString::Printf(TEXT("Graph \"%s\" has no owning Blueprint."), *Graph.GetName());
			return nullptr;
		}
		EReferenceVerb Verb = EReferenceVerb::None;
		FString Body;
		if (!ParseReference(Identity, Verb, Body, OutError))
		{
			return nullptr;
		}
		if (Verb != EReferenceVerb::None && Verb != EReferenceVerb::Entry)
		{
			OutError = FString::Printf(TEXT("\"%s\" is not an entry point: the verb \"%s\" names a node. Create it with %s."), *Identity, VerbWord(Verb), *CreateNodeFromReferenceName());
			return nullptr;
		}
		ECreateRefusal Refusal = ECreateRefusal::None;
		const FCreateContext Context{ Graph, *Blueprint, Location, OutError, Identity, Refusal };
		UEdGraphNode* Node = RouteEntryPoint(Context, Identity, Body);
		if (!Node && OutError.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Could not create an entry point for \"%s\"."), *Identity);
		}
		return Node;
	}

	UEdGraphNode* CreateFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError, ECreateRefusal* OutRefusal)
	{
		OutError.Reset();
		ECreateRefusal Refusal = ECreateRefusal::Other;
		if (OutRefusal)
		{
			*OutRefusal = Refusal;
		}
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		if (!Blueprint)
		{
			OutError = FString::Printf(TEXT("Graph \"%s\" has no owning Blueprint."), *Graph.GetName());
			return nullptr;
		}
		EReferenceVerb Verb = EReferenceVerb::None;
		FString Body;
		if (!ParseReference(Reference, Verb, Body, OutError))
		{
			return nullptr;
		}
		const FCreateContext Context{ Graph, *Blueprint, Location, OutError, Reference, Refusal };
		UEdGraphNode* Node = RouteReference(Context, Reference, Verb, Body);
		if (!Node && OutError.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Could not create a node for \"%s\"."), *Reference);
		}
		if (OutRefusal)
		{
			*OutRefusal = Node ? ECreateRefusal::None : Refusal;
		}
		return Node;
	}
}

namespace UE::BlueprintReferences
{
	UEdGraphNode* CreateNodeFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError)
	{
		return Private::CreateFromReference(Graph, Reference, Location, OutError);
	}

	UEdGraphNode* CreateNodeFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError, ECreateRefusal& OutRefusal)
	{
		return Private::CreateFromReference(Graph, Reference, Location, OutError, &OutRefusal);
	}

	UEdGraphNode* CreateEntryPoint(UEdGraph& Graph, const FString& Identity, FVector2D Location, FString& OutError)
	{
		return Private::CreateEntryPointFromIdentity(Graph, Identity, Location, OutError);
	}

	UEdGraphNode* AddTimeline(UEdGraph& EventGraph, const FString& Name, FVector2D Location, FString& OutError)
	{
		OutError.Reset();
		UBlueprint* Blueprint = EventGraph.GetTypedOuter<UBlueprint>();
		if (!Blueprint || !FBlueprintEditorUtils::DoesSupportTimelines(Blueprint) || !FBlueprintEditorUtils::IsEventGraph(&EventGraph))
		{
			OutError = FString::Printf(TEXT("Timelines live only in event graphs of Blueprints that support them; \"%s\" is not such a graph."), *EventGraph.GetName());
			return nullptr;
		}
		// The engine creates the timeline template inside the generated class and asserts that one exists.
		if (!Blueprint->GeneratedClass)
		{
			OutError = FString::Printf(TEXT("%s has no generated class to hold the timeline; compile it with CompileBlueprint, then add the timeline."),
				*Blueprint->GetName());
			return nullptr;
		}
		if (Name.IsEmpty())
		{
			OutError = TEXT("A timeline needs a name.");
			return nullptr;
		}
		if (!CheckNameLength(Name, OutError))
		{
			return nullptr;
		}
		const FName TimelineName(*Name);
		if (Blueprint->FindTimelineTemplateByVariableName(TimelineName))
		{
			TArray<FString> Existing;
			for (const UTimelineTemplate* Template : Blueprint->Timelines)
			{
				if (Template)
				{
					Existing.Add(Template->GetVariableName().ToString());
				}
			}
			OutError = FString::Printf(TEXT("A timeline named \"%s\" already exists. Timelines here: %s"), *Name, *FString::Join(Existing, TEXT(", ")));
			return nullptr;
		}
		FKismetNameValidator NameValidator(Blueprint);
		if (NameValidator.IsValid(Name) != EValidatorResult::Ok)
		{
			OutError = FString::Printf(TEXT("\"%s\" is already a function, variable or event on this Blueprint, or is not a valid name."), *Name);
			return nullptr;
		}
		UTimelineTemplate* Template = FBlueprintEditorUtils::AddNewTimeline(Blueprint, TimelineName);
		if (!Template)
		{
			OutError = FString::Printf(TEXT("The timeline \"%s\" could not be created."), *Name);
			return nullptr;
		}
		// The template exists already, so the palette's customize step reduces to naming the node after it.
		UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(UK2Node_Timeline::StaticClass());
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda(
			[TimelineName](UEdGraphNode* NewNode, bool bIsTemplateNode)
			{
				CastChecked<UK2Node_Timeline>(NewNode)->TimelineName = TimelineName;
			});
		UEdGraphNode* Node = Spawner->Invoke(&EventGraph, IBlueprintNodeBinder::FBindingSet(), Location);
		if (!Node)
		{
			FBlueprintEditorUtils::RemoveTimeline(Blueprint, Template, /*bDontRecompile*/ true);
			OutError = FString::Printf(TEXT("The timeline node \"%s\" could not be created in \"%s\"."), *Name, *EventGraph.GetName());
			return nullptr;
		}
		FinishNodeSpawn(*Node);
		return Node;
	}

	UEdGraphNode* AddComponentNode(UEdGraph& Graph, TSubclassOf<UActorComponent> ComponentClass, FVector2D Location, FString& OutError)
	{
		OutError.Reset();
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		if (!Blueprint || !FBlueprintEditorUtils::IsActorBased(Blueprint))
		{
			OutError = FString::Printf(TEXT("Add-component nodes belong to actor Blueprints; \"%s\" is not in one."), *Graph.GetName());
			return nullptr;
		}
		if (!ComponentClass)
		{
			OutError = FString::Printf(TEXT("%s needs a component class."), *GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddComponentNode).ToString());
			return nullptr;
		}
		if (!FKismetEditorUtilities::IsClassABlueprintSpawnableComponent(ComponentClass))
		{
			OutError = FString::Printf(TEXT("%s cannot be added to a Blueprint as a component."), *ComponentClass->GetName());
			return nullptr;
		}
		if (!GetDefault<UK2Node_AddComponent>()->IsCompatibleWithGraph(&Graph))
		{
			OutError = FString::Printf(TEXT("Add-component nodes cannot be placed in \"%s\"."), *Graph.GetName());
			return nullptr;
		}
		// The palette's own spawner is the creation path the editor uses, so the template is named NODE_Add<Class>-N.
		UBlueprintNodeSpawner* Found = nullptr;
		Private::ForEachRegistryAction(Graph, *Blueprint,
			[&Found, &ComponentClass](FBlueprintActionFilter&, UObject*, UBlueprintNodeSpawner* NodeSpawner)
			{
				const UBlueprintComponentNodeSpawner* ComponentSpawner = Cast<UBlueprintComponentNodeSpawner>(NodeSpawner);
				if (ComponentSpawner && ComponentSpawner->GetComponentClass() == ComponentClass->GetAuthoritativeClass())
				{
					Found = NodeSpawner;
				}
				return Found != nullptr;
			});
		if (!Found)
		{
			OutError = FString::Printf(TEXT("The palette has no add-component action for %s."), *ComponentClass->GetName());
			return nullptr;
		}
		UEdGraphNode* Node = Found->Invoke(&Graph, IBlueprintNodeBinder::FBindingSet(), Location);
		if (!Node)
		{
			OutError = FString::Printf(TEXT("The add-component node for %s could not be created."), *ComponentClass->GetName());
			return nullptr;
		}
		FinishNodeSpawn(*Node);
		return Node;
	}
}
