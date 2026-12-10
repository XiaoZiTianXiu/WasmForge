// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintPaletteIndex.h"

#include "BlueprintActionDatabase.h"
#include "BlueprintActionFilter.h"
#include "BlueprintBoundEventNodeSpawner.h"
#include "BlueprintDelegateNodeSpawner.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintEventNodeSpawner.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintReferences/BlueprintEntryFamilies.h"
#include "BlueprintReferences/BlueprintNodeReferences.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "BlueprintTypePromotion.h"
#include "BlueprintVariableNodeSpawner.h"
#include "Containers/Set.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "EditorCategoryUtils.h"
#include "Engine/Blueprint.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "K2Node.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_EventNodeInterface.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_PromotableOperator.h"
#include "K2Node_Select.h"
#include "K2Node_StructOperation.h"
#include "K2Node_Variable.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::BlueprintReferences::Private
{
	namespace
	{
		// Factory bindings (function to non-call spawners, sorted by node class name): a linear scan of the registry.
		TOptional<TMap<FObjectKey, TArray<TWeakObjectPtr<UBlueprintNodeSpawner>>>> FactoryBindingCache;

		struct FNodeTokenCache
		{
			TMap<FObjectKey, FString> TokenByClass;
			// Keyed by the lowercased token, so creation case-corrects like the listing does.
			TMap<FString, TWeakObjectPtr<UClass>> ClassByLowerToken;
		};
		TOptional<FNodeTokenCache> NodeTokenCache;

		struct FPaletteEntry
		{
			FString Reference;
			FText MenuName;
			FText Category;
			FString Owner;
			// Lowercased with spaces removed, built from the displayed menu name, category and keywords.
			FString SearchText;
		};

		struct FGraphPaletteCache
		{
			int64 Fingerprint = 0;
			// Entries hold displayed text, which a culture change rewrites.
			FString Culture;
			TArray<FPaletteEntry> Entries;
		};

		// Path keys avoid retaining graphs; the structure signature drops stale entries.
		TMap<FString, FGraphPaletteCache> GraphPaletteCache;

		struct FMacroEntry
		{
			FString Reference;
			FText Name;
			FText Category;
			TWeakObjectPtr<UEdGraph> Graph;
		};
		TOptional<TArray<FMacroEntry>> MacroEntries;

		int32 PaletteCacheHits = 0;

		// Blueprint to the structure signature it had when we last refreshed its registry entry; a query refreshes only a Blueprint that is new
		// or has changed, since each refresh clears every palette.
		TMap<FObjectKey, int64> RefreshedSignatures;

		// (Node class, signature, name) to whether a handler event spawner for it is registered; see HasHandlerSpawner.
		TMap<FString, bool> HandlerSpawnerCache;

		FBlueprintActionDatabase* SubscribedDatabase = nullptr;

		// Prevents palette probes from dirtying the asset.
		struct FPreservePackageDirty
		{
			UPackage* Package = nullptr;
			bool bWasDirty = false;

			explicit FPreservePackageDirty(const UBlueprint& Blueprint)
			{
				Package = Blueprint.GetOutermost();
				bWasDirty = Package && Package->IsDirty();
			}

			~FPreservePackageDirty()
			{
				if (Package)
				{
					Package->SetDirtyFlag(bWasDirty);
				}
			}
		};

		void EnsureDatabaseSubscribed(FBlueprintActionDatabase& Database)
		{
			if (SubscribedDatabase == &Database)
			{
				return;
			}
			SubscribedDatabase = &Database;
			// Class-keyed rows hold factory spawners and node tokens; asset-keyed churn from every edit never touches them.
			// A graph's palette lists members of other Blueprints and of every loaded class, so any entry change can make it stale.
			const auto InvalidateCaches = [](UObject* Subject)
			{
				if (Cast<UClass>(Subject))
				{
					FactoryBindingCache.Reset();
					NodeTokenCache.Reset();
				}
				GraphPaletteCache.Reset();
				HandlerSpawnerCache.Reset();
				ClearCreationClassCache();
				if (Cast<UClass>(Subject))
				{
					ClearSwitchClassCache();
				}
			};
			Database.OnEntryUpdated().AddSPLambda(&SubscriptionOwner().Get(), InvalidateCaches);
			Database.OnEntryRemoved().AddSPLambda(&SubscriptionOwner().Get(), InvalidateCaches);
			// A module that loads later can add classes and actions.
			FModuleManager::Get().OnModulesChanged().AddSPLambda(&SubscriptionOwner().Get(),
				[](FName, EModuleChangeReason)
				{
					FactoryBindingCache.Reset();
					NodeTokenCache.Reset();
					GraphPaletteCache.Reset();
					HandlerSpawnerCache.Reset();
					RefreshedSignatures.Reset();
					ClearCreationClassCache();
					ClearSwitchClassCache();
					MarkEntryFamiliesDirty();
				});
		}

		FBlueprintActionFilter MakePaletteFilter(UEdGraph& Graph, UBlueprint& Blueprint, TConstArrayView<UEdGraphPin*> ContextPins)
		{
			FBlueprintActionFilter Filter;
			Filter.Context.Graphs.Add(&Graph);
			Filter.Context.Blueprints.Add(&Blueprint);
			Filter.Context.Pins.Append(ContextPins);
			return Filter;
		}

		const TArray<TWeakObjectPtr<UBlueprintNodeSpawner>>* FactoryBindings(const UFunction* Function)
		{
			if (!Function)
			{
				return nullptr;
			}
			FBlueprintActionDatabase& Database = FBlueprintActionDatabase::Get();
			EnsureDatabaseSubscribed(Database);
			if (!FactoryBindingCache.IsSet())
			{
				FactoryBindingCache.Emplace();
				const FBlueprintActionDatabase::FActionRegistry& Registry = Database.GetAllActions();
				for (auto It(Registry.CreateConstIterator()); It; ++It)
				{
					for (UBlueprintNodeSpawner* Spawner : It->Value)
					{
						const UBlueprintFunctionNodeSpawner* FunctionSpawner = Cast<UBlueprintFunctionNodeSpawner>(Spawner);
						if (!FunctionSpawner || !FunctionSpawner->GetFunction() || !Spawner->NodeClass
							|| Spawner->NodeClass->IsChildOf(UK2Node_CallFunction::StaticClass()))
						{
							continue;
						}
						FactoryBindingCache->FindOrAdd(FObjectKey(FunctionSpawner->GetFunction())).Add(Spawner);
					}
				}
				for (TPair<FObjectKey, TArray<TWeakObjectPtr<UBlueprintNodeSpawner>>>& Pair : *FactoryBindingCache)
				{
					Pair.Value.Sort([](const TWeakObjectPtr<UBlueprintNodeSpawner>& A, const TWeakObjectPtr<UBlueprintNodeSpawner>& B)
					{
						return GetNameSafe(A.Get() ? A->NodeClass.Get() : nullptr) < GetNameSafe(B.Get() ? B->NodeClass.Get() : nullptr);
					});
				}
			}
			return FactoryBindingCache->Find(FObjectKey(Function));
		}

		/** Actions whose nodes create only through entry spellings (node kinds that name themselves, component bound
		 *  events): listing every key, axis and action separately would only add noise, so they stay unlisted. */
		bool IsEntryHeadAction(const UBlueprintNodeSpawner& NodeSpawner)
		{
			return NodeSpawner.NodeClass && IsEntryHeadNodeClass(*NodeSpawner.NodeClass.Get());
		}

		const FNodeTokenCache& NodeTokens()
		{
			FBlueprintActionDatabase& Database = FBlueprintActionDatabase::Get();
			EnsureDatabaseSubscribed(Database);
			if (!NodeTokenCache.IsSet())
			{
				NodeTokenCache.Emplace();
				TMap<FString, TArray<UClass*>> ClassesByToken;
				const FBlueprintActionDatabase::FActionRegistry& Registry = Database.GetAllActions();
				for (auto It(Registry.CreateConstIterator()); It; ++It)
				{
					UClass* KeyClass = Cast<UClass>(It->Key.ResolveObjectPtr());
					// Event-spawning classes are entries, never tokens; composite-derived nodes (math expressions)
					// carry a bound graph the token cannot recreate.
					if (!KeyClass || !KeyClass->GetName().StartsWith(NodeClassNamePrefix, ESearchCase::CaseSensitive)
						|| KeyClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
						|| KeyClass->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass())
						|| KeyClass->ImplementsInterface(UK2Node_ReferenceIdentityInterface::StaticClass())
						|| IsBuiltInEntryClass(*KeyClass)
						|| KeyClass->IsChildOf(UK2Node_Composite::StaticClass())
						// A select spells its index type, which the plain token cannot carry.
						|| KeyClass->IsChildOf(UK2Node_Select::StaticClass()))
					{
						continue;
					}
					for (const UBlueprintNodeSpawner* Spawner : It->Value)
					{
						if (!Spawner || Spawner->GetClass() != UBlueprintNodeSpawner::StaticClass()
							|| Spawner->NodeClass != KeyClass || Spawner->CustomizeNodeDelegate.IsBound())
						{
							continue;
						}
						// A type-reference row that claims the spawner owns the identity; one that declines leaves the class to the token.
						if (const FTypeRefRow* Row = TypeRefRowFor(KeyClass);
							Row && (!Row->FromSpawner || !TypeRefReferenceForSpawner(*Row, *Spawner).IsEmpty()))
						{
							continue;
						}
						ClassesByToken.FindOrAdd(NodeTokenForClassName(*KeyClass)).AddUnique(KeyClass);
						break;
					}
				}
				for (const TPair<FString, TArray<UClass*>>& Pair : ClassesByToken)
				{
					// A short name two modules both bear spells neither class.
					if (Pair.Value.Num() == 1)
					{
						NodeTokenCache->TokenByClass.Add(FObjectKey(Pair.Value[0]), Pair.Key);
						NodeTokenCache->ClassByLowerToken.Add(Pair.Key.ToLower(), Pair.Value[0]);
					}
				}
			}
			return NodeTokenCache.GetValue();
		}

		UClass* ClassForNodeToken(const FString& Token)
		{
			const TWeakObjectPtr<UClass>* Found = NodeTokens().ClassByLowerToken.Find(Token.ToLower());
			return Found ? Found->Get() : nullptr;
		}

		/** The reference one palette action lists under, empty for actions that list nothing. Members spell
		 *  references, token classes their token; actions with neither list nothing. */
		FString ActionReference(UBlueprint& Blueprint, const UBlueprintNodeSpawner& NodeSpawner, FString& OutOwner)
		{
			if (IsEntryHeadAction(NodeSpawner))
			{
				return FString();
			}
			// A node kind that names itself lists under the identity its palette action configures.
			if (NodeSpawner.NodeClass && NodeSpawner.NodeClass->ImplementsInterface(UK2Node_ReferenceIdentityInterface::StaticClass()))
			{
				const UEdGraphNode* Template = FindNodeFamilyForClass(NodeSpawner.NodeClass) ? NodeSpawner.GetTemplateNode() : nullptr;
				return Template ? NodeFamilyIdentityForNode(*Template) : FString();
			}
			if (NodeSpawner.NodeClass && NodeSpawner.NodeClass->IsChildOf(UK2Node_Select::StaticClass()))
			{
				// The palette places a bool select; the index type changes only when a wire retypes it.
				return MakeReference(EReferenceVerb::Select, FindSelectIndexWord(UEdGraphSchema_K2::PC_Boolean)->Word);
			}
			if (NodeSpawner.NodeClass)
			{
				if (const FString* Token = NodeTokenForClass(*NodeSpawner.NodeClass.Get()))
				{
					return *Token;
				}
			}
			if (NodeSpawner.NodeClass)
			{
				if (const FTypeRefRow* Row = TypeRefRowFor(NodeSpawner.NodeClass))
				{
					// A row without a listing side lists nothing; its enums already list through the enum-switch spawners.
					if (!Row->FromSpawner)
					{
						return FString();
					}
					const FString Reference = TypeRefReferenceForSpawner(*Row, NodeSpawner);
					if (!Reference.IsEmpty())
					{
						return Reference;
					}
				}
			}

			const EReferenceVerb Verb = NodeSpawner.NodeClass ? VerbForNodeClass(*NodeSpawner.NodeClass.Get()) : EReferenceVerb::None;
			const auto MemberReference = [&Blueprint, &OutOwner, Verb](const UClass& Owner, const FString& Member)
			{
				OutOwner = MemberOwnerSpelling(Owner, &Blueprint);
				return MakeReference(Verb, OutOwner + MemberSeparator + Member);
			};

			if (const UBlueprintFunctionNodeSpawner* FunctionSpawner = Cast<UBlueprintFunctionNodeSpawner>(&NodeSpawner))
			{
				// A promotable-operator spawner is keyed by operation, not by one function.
				const UFunction* Function = FunctionSpawner->NodeClass && FunctionSpawner->NodeClass->IsChildOf(UK2Node_PromotableOperator::StaticClass())
					? nullptr : FunctionSpawner->GetFunction();
				// A function lists only when creation would accept it, which leaves out the internal stubs the compiler makes for bound events and timelines.
				if (Function && Function->GetOwnerClass() && IsCallableFunction(Blueprint, *Function))
				{
					return MemberReference(*Function->GetOwnerClass(), MemberSpelling(*Function));
				}
			}
			else if (const UBlueprintDelegateNodeSpawner* DelegateSpawner = Cast<UBlueprintDelegateNodeSpawner>(&NodeSpawner))
			{
				const FMulticastDelegateProperty* Property = DelegateSpawner->GetDelegateProperty();
				// A dispatcher operation lists only when creation accepts it.
				if (Property && Property->GetOwnerClass() && NodeSpawner.NodeClass && IsMemberDelegateNodeClass(*NodeSpawner.NodeClass.Get())
					&& MemberOperationRefusal(*Property, *MemberAccessScope(*Property->GetOwnerClass(), Blueprint), Verb, Blueprint).IsEmpty())
				{
					return MemberReference(*Property->GetOwnerClass(), MemberSpelling(*Property));
				}
			}
			else if (NodeSpawner.NodeClass && NodeSpawner.NodeClass->IsChildOf(UK2Node_MacroInstance::StaticClass()))
			{
				// The registry keys a macro spawner by its owning asset; the template node has the graph.
				if (const UK2Node_MacroInstance* Template = Cast<UK2Node_MacroInstance>(NodeSpawner.GetTemplateNode()))
				{
					if (const UEdGraph* MacroGraph = Template->GetMacroGraph())
					{
						return MacroReference(*MacroGraph, &Blueprint);
					}
				}
			}
			else if (const UBlueprintEventNodeSpawner* EventSpawner = !NodeSpawner.IsA<UBlueprintBoundEventNodeSpawner>()
				? Cast<UBlueprintEventNodeSpawner>(&NodeSpawner) : nullptr)
			{
				// Override events list as entry points, callable or not; a custom-named registration lists nothing, and a
				// node class the library does not read would not come back as itself.
				const UFunction* Function = EventSpawner->GetEventFunction();
				if (Function && Function->GetOwnerClass() && NodeSpawner.NodeClass == UK2Node_Event::StaticClass() && CanImplementAsEvent(Blueprint, *Function))
				{
					OutOwner = MemberOwnerSpelling(*Function->GetOwnerClass(), &Blueprint);
					return MakeReference(EReferenceVerb::Entry, OutOwner + MemberSeparator + MemberSpelling(*Function));
				}
			}
			else if (const UBlueprintVariableNodeSpawner* VariableSpawner = Cast<UBlueprintVariableNodeSpawner>(&NodeSpawner))
			{
				if (const FProperty* Property = VariableSpawner->GetVarProperty())
				{
					if (VariableSpawner->IsLocalVariable())
					{
						return MakeReference(Verb, FString(LocalOwner) + MemberSeparator + MemberSpelling(*Property));
					}
					// A getter or setter lists only when creation accepts it.
					if (Property->GetOwnerClass() && MemberOperationRefusal(*Property, *MemberAccessScope(*Property->GetOwnerClass(), Blueprint), Verb, Blueprint).IsEmpty())
					{
						return MemberReference(*Property->GetOwnerClass(), MemberSpelling(*Property));
					}
				}
			}
			return FString();
		}

		FString PaletteSearchKey(const FString& Text)
		{
			FString Key = Text.ToLower();
			Key.ReplaceInline(TEXT(" "), TEXT(""), ESearchCase::CaseSensitive);
			return Key;
		}

		FPaletteEntry MakePaletteEntry(FString Reference, FString Owner, const FText& MenuName, const FText& Category, const FText& Keywords)
		{
			FPaletteEntry Entry;
			Entry.SearchText = PaletteSearchKey(FString::Printf(TEXT("%s|%s|%s"), *MenuName.ToString(), *Category.ToString(), *Keywords.ToString()));
			Entry.Reference = MoveTemp(Reference);
			Entry.Owner = MoveTemp(Owner);
			Entry.MenuName = MenuName;
			Entry.Category = Category;
			return Entry;
		}

		void ListPaletteEntries(UEdGraph& Graph, UBlueprint& Blueprint, TConstArrayView<UEdGraphPin*> ContextPins, TArray<FPaletteEntry>& OutEntries)
		{
			TSet<FString> Listed;
			ForEachRegistryAction(Graph, Blueprint, ContextPins,
				[&Blueprint, &OutEntries, &Listed](FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)
				{
					FBlueprintActionInfo Action(ActionObject, NodeSpawner);
					if (Filter.IsFiltered(Action))
					{
						return false;
					}
					const FBlueprintActionUiSpec UiSpec = NodeSpawner->GetUiSpec(Filter.Context, Action.GetBindings());
					FString Owner;
					FString Reference = ActionReference(Blueprint, *NodeSpawner, Owner);
					if (Reference.IsEmpty())
					{
						return false;
					}
					bool bAlreadyListed = false;
					Listed.Add(Reference + TEXT("\n") + UiSpec.MenuName.ToString(), &bAlreadyListed);
					if (!bAlreadyListed)
					{
						OutEntries.Add(MakePaletteEntry(MoveTemp(Reference), MoveTemp(Owner), UiSpec.MenuName, UiSpec.Category, UiSpec.Keywords));
					}
					return false;
				});
		}

		void EnsureMacros()
		{
			if (MacroEntries.IsSet())
			{
				return;
			}
			// Set before loading so a missing library is attempted once per process, not on every query.
			MacroEntries.Emplace();
			const UBlueprint* MacrosAsset = LoadObject<UBlueprint>(nullptr, UE::BlueprintGraph::StandardMacrosLibraryPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!MacrosAsset)
			{
				return;
			}
			for (UEdGraph* MacroGraph : MacrosAsset->MacroGraphs)
			{
				if (!MacroGraph || MacroGraph->HasAnyFlags(RF_Transient))
				{
					continue;
				}
				FMacroEntry Entry;
				// Another Blueprint's context, so the spelling is the library path rather than "self".
				Entry.Reference = MacroReference(*MacroGraph, nullptr);
				Entry.Graph = MacroGraph;
				Entry.Name = FText::FromString(MacroGraph->GetName());
				const FKismetUserDeclaredFunctionMetadata* Metadata = UK2Node_MacroInstance::GetAssociatedGraphMetadata(MacroGraph);
				Entry.Category = Metadata && !Metadata->Category.IsEmpty()
					? Metadata->Category : FEditorCategoryUtils::GetCommonCategory(FCommonEditorCategory::Utilities);
				MacroEntries->Add(MoveTemp(Entry));
			}
		}

		// A macro the palette filter rejected for this graph must not come back through the library fallback; creation would refuse it the same way.
		bool MacroAllowedInGraph(const FMacroEntry& Macro, UEdGraph& Graph, UBlueprint& Blueprint)
		{
			UEdGraph* MacroGraph = Macro.Graph.Get();
			if (!MacroGraph)
			{
				return false;
			}
			UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(UK2Node_MacroInstance::StaticClass());
			Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda(
				[MacroGraph](UEdGraphNode* NewNode, bool bIsTemplateNode)
				{
					CastChecked<UK2Node_MacroInstance>(NewNode)->SetMacroGraph(MacroGraph);
				});
			UEdGraphNode* Template = nullptr;
			{
				const FTemplateCacheScope TemplateScope;
				Template = Spawner->GetTemplateNode(&Graph);
			}
			FString Reasons;
			const bool bAllowed = Template && IsNodeAllowedInGraph(*Template, Graph, Blueprint, Reasons);
			// Left cached, the template would hold the macro library until the spawner is collected.
			Spawner->ClearCachedTemplateNode();
			return bAllowed;
		}

		void BuildPaletteEntries(UEdGraph& Graph, UBlueprint& Blueprint, int64 Fingerprint, TConstArrayView<UEdGraphPin*> ContextPins, TArray<FPaletteEntry>& OutEntries)
		{
			FPreservePackageDirty DirtyGuard(Blueprint);
			// The database refreshes a Blueprint on its own schedule, which a member added a moment ago has not met.
			const int64* Refreshed = RefreshedSignatures.Find(FObjectKey(&Blueprint));
			if (!Refreshed || *Refreshed != Fingerprint)
			{
				FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
				RefreshedSignatures.Add(FObjectKey(&Blueprint), Fingerprint);
			}
			ListPaletteEntries(Graph, Blueprint, ContextPins, OutEntries);
			// A loaded macro library's actions list under the same spelling, so only unlisted macros are added. Pins never restrict macros.
			EnsureMacros();
			for (const FMacroEntry& Macro : *MacroEntries)
			{
				if (!OutEntries.ContainsByPredicate([&Macro](const FPaletteEntry& Entry) { return Entry.Reference == Macro.Reference; })
					&& MacroAllowedInGraph(Macro, Graph, Blueprint))
				{
					OutEntries.Add(MakePaletteEntry(Macro.Reference, FString(), Macro.Name, Macro.Category, FText::GetEmpty()));
				}
			}
		}

		const TArray<FPaletteEntry>& PaletteEntriesFor(UEdGraph& Graph, UBlueprint& Blueprint)
		{
			const FString GraphKey = Graph.GetPathName();
			const int64 Fingerprint = UBlueprintEditorLibrary::GetSkeletonStructureSignature(&Blueprint);
			const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
			if (const FGraphPaletteCache* Cached = GraphPaletteCache.Find(GraphKey))
			{
				if (Cached->Fingerprint == Fingerprint && Cached->Culture == Culture)
				{
					++PaletteCacheHits;
					return Cached->Entries;
				}
				if (Cached->Fingerprint != Fingerprint)
				{
					// A structural change affects every graph of the Blueprint: a new variable adds actions to all of them.
					InvalidatePalette(Blueprint);
				}
			}

			FGraphPaletteCache Fresh;
			Fresh.Fingerprint = Fingerprint;
			Fresh.Culture = Culture;
			BuildPaletteEntries(Graph, Blueprint, Fingerprint, TConstArrayView<UEdGraphPin*>(), Fresh.Entries);
			return GraphPaletteCache.Add(GraphKey, MoveTemp(Fresh)).Entries;
		}

		FBlueprintNodeReferenceMatch ToMatch(const FPaletteEntry& Entry)
		{
			FBlueprintNodeReferenceMatch Match;
			Match.Reference = Entry.Reference;
			Match.PaletteName = Entry.MenuName;
			Match.Category = Entry.Category;
			Match.Owner = Entry.Owner;
			return Match;
		}
	}

	const TSharedRef<FSubscriptionOwner>& SubscriptionOwner()
	{
		static const TSharedRef<FSubscriptionOwner> Owner = MakeShared<FSubscriptionOwner>();
		return Owner;
	}

	void EnsureOwnActionsRegistered(UBlueprint* Blueprint)
	{
		if (!Blueprint)
		{
			return;
		}
		FBlueprintActionDatabase& ActionDatabase = FBlueprintActionDatabase::Get();
		if (!ActionDatabase.GetAllActions().Find(FObjectKey(Blueprint)))
		{
			ActionDatabase.RefreshAssetActions(Blueprint);
		}
	}

	void ForEachRegistryAction(UEdGraph& Graph, UBlueprint& Blueprint, TConstArrayView<UEdGraphPin*> ContextPins,
		TFunctionRef<bool(FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)> Visit)
	{
		// Some nodes' graph checks read the generated class's default object, so a Blueprint without a class has no palette.
		if (!Blueprint.GeneratedClass)
		{
			return;
		}
		// Visits test filters and read template nodes; callers spawn after the walk, outside this scope.
		const FTemplateCacheScope TemplateScope;
		// Registration mutates the registry, so it happens before the iterator exists.
		EnsureOwnActionsRegistered(&Blueprint);
		FBlueprintActionFilter Filter = MakePaletteFilter(Graph, Blueprint, ContextPins);
		FBlueprintActionDatabase& ActionDatabase = FBlueprintActionDatabase::Get();
		/** A visit can load an asset, and the database registers a loaded asset's actions at once. The walk takes the keys up
		 *  front and finds each list again at every step, so a change during a visit can't invalidate it. Keys added during
		 *  the walk aren't visited, and a list replaced mid-walk resumes by index, so an action can be skipped or repeated. */
		TArray<FObjectKey> Keys;
		ActionDatabase.GetAllActions().GetKeys(Keys);
		for (const FObjectKey& Key : Keys)
		{
			UObject* ActionObject = Key.ResolveObjectPtr();
			if (!ActionObject)
			{
				// Dead entries are queued for removal like the palette UI does.
				ActionDatabase.DeferredRemoveEntry(Key);
				continue;
			}
			for (int32 Index = 0;; ++Index)
			{
				const FBlueprintActionDatabase::FActionList* Actions = ActionDatabase.GetAllActions().Find(Key);
				if (!Actions || !Actions->IsValidIndex(Index))
				{
					break;
				}
				UBlueprintNodeSpawner* Registered = (*Actions)[Index].Get();
				if (Registered != nullptr && Visit(Filter, ActionObject, Registered))
				{
					return;
				}
			}
		}
	}

	UBlueprintNodeSpawner* FindFactorySpawner(const UFunction* Function, const UClass* NodeClass)
	{
		const TArray<TWeakObjectPtr<UBlueprintNodeSpawner>>* Bindings = FactoryBindings(Function);
		if (!Bindings || Bindings->IsEmpty())
		{
			return nullptr;
		}
		if (!NodeClass)
		{
			return (*Bindings)[0].Get();
		}
		for (const TWeakObjectPtr<UBlueprintNodeSpawner>& Spawner : *Bindings)
		{
			if (Spawner.IsValid() && Spawner->NodeClass == NodeClass)
			{
				return Spawner.Get();
			}
		}
		return nullptr;
	}

	int32 FactorySpawnerCount(const UFunction* Function)
	{
		const TArray<TWeakObjectPtr<UBlueprintNodeSpawner>>* Bindings = FactoryBindings(Function);
		return Bindings ? Bindings->Num() : 0;
	}

	bool HasHandlerSpawner(const UClass* NodeClass, const UFunction& Signature, FName Name)
	{
		FBlueprintActionDatabase& Database = FBlueprintActionDatabase::Get();
		EnsureDatabaseSubscribed(Database);
		const FString Key = (NodeClass ? NodeClass->GetPathName() : FString(TEXT("*"))) + PartSeparator + Signature.GetPathName() + PartSeparator + Name.ToString();
		if (const bool* Cached = HandlerSpawnerCache.Find(Key))
		{
			return *Cached;
		}
		const UClass* WantedOwner = AuthoritativeOrSelf(Signature.GetOwnerClass());
		bool bFound = false;
		bool bUnknown = false;
		const FTemplateCacheScope TemplateScope;
		const FBlueprintActionDatabase::FActionRegistry& Registry = Database.GetAllActions();
		for (auto It(Registry.CreateConstIterator()); It && !bFound; ++It)
		{
			for (const TObjectPtr<UBlueprintNodeSpawner>& Registered : It->Value)
			{
				const UBlueprintEventNodeSpawner* EventSpawner = Cast<UBlueprintEventNodeSpawner>(Registered.Get());
				if (!EventSpawner || !EventSpawner->IsForCustomEvent() || !EventSpawner->NodeClass
					|| (NodeClass ? EventSpawner->NodeClass != NodeClass : EventSpawner->NodeClass == UK2Node_Event::StaticClass())
					|| !EventSpawner->NodeClass->IsChildOf(UK2Node_Event::StaticClass()) || EventSpawner->NodeClass->IsChildOf(UK2Node_CustomEvent::StaticClass()))
				{
					continue;
				}
				const UK2Node_Event* Template = Cast<UK2Node_Event>(EventSpawner->GetTemplateNode());
				if (!Template)
				{
					// A fresh editor may not be able to build the template yet; that says nothing about the registration.
					bUnknown = true;
					continue;
				}
				const UFunction* TemplateSignature = Template->FindEventSignatureFunction();
				if (TemplateSignature && Template->CustomFunctionName == Name && TemplateSignature->GetFName() == Signature.GetFName()
					&& AuthoritativeOrSelf(TemplateSignature->GetOwnerClass()) == WantedOwner)
				{
					bFound = true;
					break;
				}
			}
		}
		if (bFound || !bUnknown)
		{
			HandlerSpawnerCache.Add(Key, bFound);
		}
		return bFound;
	}

	UBlueprintNodeSpawner* FindSignatureEventSpawner(UEdGraph& Graph, UBlueprint& Blueprint, const UFunction* Function, const FString& EventName, bool& OutFiltered)
	{
		OutFiltered = false;
		if (!Function || EventName.IsEmpty())
		{
			return nullptr;
		}
		const FName WantedName(*EventName);
		const UClass* WantedOwner = AuthoritativeOrSelf(Function->GetOwnerClass());
		UBlueprintNodeSpawner* Found = nullptr;
		bool bMatchedButFiltered = false;
		ForEachRegistryAction(Graph, Blueprint,
			[&Found, &bMatchedButFiltered, &WantedName, WantedOwner, Function](FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)
			{
				const UBlueprintEventNodeSpawner* EventSpawner = Cast<UBlueprintEventNodeSpawner>(NodeSpawner);
				// Only a custom-named event action can name a handler: an action built from a function alone spawns
				// that function's override, whose name is the function's. Plain custom events borrow no signature.
				if (!EventSpawner || !EventSpawner->IsForCustomEvent() || !NodeSpawner->NodeClass
					|| !NodeSpawner->NodeClass->IsChildOf(UK2Node_Event::StaticClass())
					|| NodeSpawner->NodeClass->IsChildOf(UK2Node_CustomEvent::StaticClass()))
				{
					return false;
				}
				// The template node carries the registration's identity: the name it configures and the signature it references.
				const UK2Node_Event* Template = Cast<UK2Node_Event>(NodeSpawner->GetTemplateNode());
				const UFunction* Signature = Template ? Template->FindEventSignatureFunction() : nullptr;
				if (!Signature || Template->CustomFunctionName != WantedName
					|| Signature->GetFName() != Function->GetFName()
					|| AuthoritativeOrSelf(Signature->GetOwnerClass()) != WantedOwner)
				{
					return false;
				}
				FBlueprintActionInfo Action(ActionObject, NodeSpawner);
				// A filtered action does not belong in this graph; the caller refuses rather than make another class.
				if (!Filter.IsFiltered(Action))
				{
					Found = NodeSpawner;
				}
				else
				{
					bMatchedButFiltered = true;
				}
				return Found != nullptr;
			});
		OutFiltered = !Found && bMatchedButFiltered;
		return Found;
	}

	int32 PaletteCacheHitCount()
	{
		return PaletteCacheHits;
	}

	void ResetPaletteCaches()
	{
		FactoryBindingCache.Reset();
		NodeTokenCache.Reset();
		GraphPaletteCache.Reset();
		HandlerSpawnerCache.Reset();
		RefreshedSignatures.Reset();
		ClearCreationClassCache();
		ClearSwitchClassCache();
		MacroEntries.Reset();
		MarkEntryFamiliesDirty();
	}

	void EnsureInvalidationSubscribed()
	{
		Private::EnsureDatabaseSubscribed(FBlueprintActionDatabase::Get());
	}
}

namespace UE::BlueprintReferences
{
	void ReleasePaletteSubscriptions()
	{
		FModuleManager::Get().OnModulesChanged().RemoveAll(&Private::SubscriptionOwner().Get());
		if (FBlueprintActionDatabase* Database = FBlueprintActionDatabase::TryGet())
		{
			Database->OnEntryUpdated().RemoveAll(&Private::SubscriptionOwner().Get());
			Database->OnEntryRemoved().RemoveAll(&Private::SubscriptionOwner().Get());
		}
		Private::SubscribedDatabase = nullptr;
		Private::ResetPaletteCaches();
		Private::ResetNodeReferenceCaches();
		Private::ResetNamingCensus();
	}

	void InvalidatePalette(UBlueprint& Blueprint)
	{
		// A graph's path is its Blueprint's path plus ':' and the graph's name.
		const FString GraphPrefix = Blueprint.GetPathName() + SUBOBJECT_DELIMITER;
		for (auto It = Private::GraphPaletteCache.CreateIterator(); It; ++It)
		{
			if (It.Key().StartsWith(GraphPrefix, ESearchCase::CaseSensitive))
			{
				It.RemoveCurrent();
			}
		}
	}

	void FinishNodeSpawn(UEdGraphNode& Node)
	{
		UK2Node* K2Node = Cast<UK2Node>(&Node);
		UBlueprint* Blueprint = K2Node ? FBlueprintEditorUtils::FindBlueprintForNode(K2Node) : nullptr;
		if (!Blueprint || K2Node->GetSchema()->MarkBlueprintDirtyFromNewNode(Blueprint, K2Node))
		{
			return;
		}
		if (K2Node->NodeCausesStructuralBlueprintChange())
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		}
		else
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		}
	}

	const FString* NodeTokenForClass(const UClass& NodeClass)
	{
		return Private::NodeTokens().TokenByClass.Find(FObjectKey(&NodeClass));
	}

	FString GetNodeToken(const UClass& NodeClass)
	{
		const FString* Token = NodeTokenForClass(NodeClass);
		return Token ? *Token : FString();
	}

	UEdGraphNode* CreateFromToken(UEdGraph& Graph, UBlueprint& Blueprint, const FString& Token, FVector2D Location, bool& bOutRefusedGraph)
	{
		UClass* TokenClass = Private::ClassForNodeToken(Token);
		const UK2Node* TemplateNode = TokenClass ? Cast<UK2Node>(TokenClass->GetDefaultObject()) : nullptr;
		// The compatibility check stands in for the action filter a registry spawn applies (a return node refuses event graphs).
		bOutRefusedGraph = TemplateNode && !TemplateNode->IsCompatibleWithGraph(&Graph);
		if (!TemplateNode || bOutRefusedGraph)
		{
			return nullptr;
		}
		UEdGraphNode* Spawned = UBlueprintNodeSpawner::Create(TokenClass)->Invoke(&Graph, IBlueprintNodeBinder::FBindingSet(), Location);
		if (Spawned)
		{
			FinishNodeSpawn(*Spawned);
		}
		return Spawned;
	}

	namespace Private
	{
		TArray<FBlueprintNodeReferenceMatch> MatchEntries(TConstArrayView<FPaletteEntry> Entries, const FString& Wanted)
		{
			// Palette order depends on which modules are loaded, so a node named exactly by the query could otherwise sort past a caller's cutoff.
			TArray<FBlueprintNodeReferenceMatch> Matches;
			TArray<FBlueprintNodeReferenceMatch> PrefixMatches;
			TArray<FBlueprintNodeReferenceMatch> OtherMatches;
			for (const FPaletteEntry& Entry : Entries)
			{
				// A query that is itself a reference matches by reference as well as by displayed text.
				const FString ReferenceKey = PaletteSearchKey(Entry.Reference);
				if (!Entry.SearchText.Contains(Wanted, ESearchCase::CaseSensitive)
					&& !ReferenceKey.Contains(Wanted, ESearchCase::CaseSensitive))
				{
					continue;
				}
				const FString MenuKey = PaletteSearchKey(Entry.MenuName.ToString());
				if (MenuKey == Wanted || ReferenceKey == Wanted)
				{
					Matches.Add(ToMatch(Entry));
				}
				else if (MenuKey.StartsWith(Wanted, ESearchCase::CaseSensitive))
				{
					PrefixMatches.Add(ToMatch(Entry));
				}
				else
				{
					OtherMatches.Add(ToMatch(Entry));
				}
			}
			Matches.Append(MoveTemp(PrefixMatches));
			Matches.Append(MoveTemp(OtherMatches));
			return Matches;
		}
	}

	TArray<FBlueprintNodeReferenceMatch> FindNodeReferences(UEdGraph& Graph, const FString& Query)
	{
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		const FString Wanted = Private::PaletteSearchKey(Query);
		if (!Blueprint || Wanted.IsEmpty())
		{
			return {};
		}
		return Private::MatchEntries(Private::PaletteEntriesFor(Graph, *Blueprint), Wanted);
	}

	TArray<FBlueprintNodeReferenceMatch> FindNodeReferences(UEdGraph& Graph, const FString& Query, TConstArrayView<UEdGraphPin*> ContextPins)
	{
		if (ContextPins.IsEmpty())
		{
			return FindNodeReferences(Graph, Query);
		}
		// Pins are checked first so a bad pin is reported even when the query would match nothing.
		for (const UEdGraphPin* Pin : ContextPins)
		{
			const UEdGraphNode* PinNode = Pin ? Pin->GetOwningNodeUnchecked() : nullptr;
			if (!PinNode || PinNode->GetGraph() != &Graph)
			{
				UE_LOGF(LogBlueprintEditorLib, Warning, "FindNodeReferences: a context pin is null or belongs to a graph other than '%ls'", *Graph.GetPathName());
				return {};
			}
		}
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		const FString Wanted = Private::PaletteSearchKey(Query);
		if (!Blueprint || Wanted.IsEmpty())
		{
			return {};
		}
		// The graph cache has no pin dimension, so a pinned query lists fresh and leaves the cache alone.
		TArray<Private::FPaletteEntry> Entries;
		Private::BuildPaletteEntries(Graph, *Blueprint, UBlueprintEditorLibrary::GetSkeletonStructureSignature(Blueprint), ContextPins, Entries);
		return Private::MatchEntries(Entries, Wanted);
	}

	TArray<FBlueprintNodeReferenceMatch> FindReferencesForPaletteEntry(UEdGraph& Graph, const FString& MenuText)
	{
		TArray<FBlueprintNodeReferenceMatch> Matches;
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		const FString Wanted = Private::PaletteSearchKey(MenuText);
		if (!Blueprint || Wanted.IsEmpty())
		{
			return Matches;
		}
		for (const Private::FPaletteEntry& Entry : Private::PaletteEntriesFor(Graph, *Blueprint))
		{
			// Match the text as the palette shows it in the current language, and its source (English)
			// text, so a caller naming an entry in English finds it in a localized editor too.
			const auto MatchesText = [&Wanted](const FString& MenuName, const FString& Category)
			{
				return Private::PaletteSearchKey(MenuName) == Wanted
					|| Private::PaletteSearchKey(Category + TEXT("|") + MenuName) == Wanted;
			};
			if (MatchesText(Entry.MenuName.ToString(), Entry.Category.ToString())
				|| MatchesText(Entry.MenuName.BuildSourceString(), Entry.Category.BuildSourceString()))
			{
				Matches.Add(Private::ToMatch(Entry));
			}
		}
		return Matches;
	}

	TArray<FBlueprintNodeReferenceMatch> GetPaletteEntriesForReference(UEdGraph& Graph, const FString& Reference)
	{
		TArray<FBlueprintNodeReferenceMatch> Matches;
		UBlueprint* Blueprint = Graph.GetTypedOuter<UBlueprint>();
		const FString Wanted = Reference.TrimStart();
		if (!Blueprint || Wanted.IsEmpty())
		{
			return Matches;
		}
		for (const Private::FPaletteEntry& Entry : Private::PaletteEntriesFor(Graph, *Blueprint))
		{
			if (Entry.Reference.Equals(Wanted, ESearchCase::IgnoreCase))
			{
				Matches.Add(Private::ToMatch(Entry));
			}
		}
		return Matches;
	}
}
