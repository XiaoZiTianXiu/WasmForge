// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Shipped Editor and asset definition tests.
// Every asset is transient (CreateFactoryObject into a /Temp package); every editor opened is closed and every asset created is deleted in AFTER_EACH.
// Slate-level checks drive the real workspace editor: tabs through its FTabManager, toolkit commands through its
// FUICommandList, and outliner commands by temporarily giving the command a unique chord and sending that key to the
// outliner widget (the outliner command lists are private to the outliner mode).

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "AnimNextTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

#include "AnimAssetFindReplace.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/RigVMEdGraph.h"
#include "Tools/BaseAssetToolkit.h"
#include "Editor.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "FindInAnimNextRigVMAsset.h"
#include "FindInGraph.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "ISceneOutlinerTreeItem.h"
#include "Module/AnimNextModule.h"
#include "Param/ParamType.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "SSceneOutliner.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Editor/RigVMEditorTools.h"
#include "ObjectTools.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/UAFVariableScope.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWidget.h"

namespace UE::UAF::Coverage::Editor
{
	// Asset creation

	struct FAssetTypeInfo
	{
		const TCHAR* Label;
		const TCHAR* FactoryPath;
		const TCHAR* ClassOverridePath;	// for factories that create a caller-chosen subclass (ChooserTableFactory)
		const TCHAR* DisplayName;		// expected UAssetDefinition display name
	};

	// Asset types the docs say open in the UAF Workspace editor (G1-146)
	static const FAssetTypeInfo WorkspaceAssetTypes[] =
	{
		{ TEXT("System"),           TEXT("/Script/UAFEditor.UAFSystemFactory"),                 nullptr, TEXT("UAF System") },
		{ TEXT("SharedVariables"),  TEXT("/Script/UAFEditor.UAFSharedVariablesFactory"),        nullptr, TEXT("UAF Shared Variables") },
		{ TEXT("StateTree"),        TEXT("/Script/UAFStateTreeEditor.AnimNextStateTreeFactory"), nullptr, TEXT("UAF State Tree") },
		{ TEXT("ChooserTable"),     TEXT("/Script/ChooserEditor.ChooserTableFactory"),          TEXT("/Script/UAFChooser.UAFAnimChooserTable"), TEXT("UAF Anim Chooser Table") },
		{ TEXT("AnimTree"),         TEXT("/Script/UAFAnimNodeEditor.UAFAnimTreeAssetFactory"),  nullptr, TEXT("UAF Anim Tree") },
		{ TEXT("LayerStack"),       TEXT("/Script/UAFLayeringEditor.UAFLayerStackFactory"),     nullptr, TEXT("UAF Layer Stack") },
		{ TEXT("NotifyHandler"),    TEXT("/Script/UAFEditor.UAFNotifyHandlerFactory"),          nullptr, TEXT("UAF Notify Handler") },
		{ TEXT("AnimGraph"),        TEXT("/Script/UAFAnimGraphEditor.UAFAnimGraphFactory"),     nullptr, TEXT("UAF Animation Graph") },
	};

	// Asset types with their own (non-workspace) editors
	static const FAssetTypeInfo StandaloneAssetTypes[] =
	{
		{ TEXT("SetBinding"),       TEXT("/Script/UAFEditor.AbstractSkeletonSetBindingFactory"),      nullptr, TEXT("UAF Set Binding") },
		{ TEXT("SetCollection"),    TEXT("/Script/UAFEditor.AbstractSkeletonSetCollectionFactory"),   nullptr, TEXT("UAF Set Collection") },
		{ TEXT("LabelBinding"),     TEXT("/Script/UAFEditor.AbstractSkeletonLabelBindingFactory"),    nullptr, TEXT("UAF Label Binding") },
		{ TEXT("LabelCollection"),  TEXT("/Script/UAFEditor.AbstractSkeletonLabelCollectionFactory"), nullptr, TEXT("UAF Label Collection") },
	};

	// Every asset CreateAsset made during the current test, deleted by the fixture's AFTER_EACH (which also drops its Asset Registry entry)
	static TArray<TWeakObjectPtr<UObject>> CreatedAssets;

	static UObject* CreateAsset(const FAssetTypeInfo& InInfo, const FString& InName = FString())
	{
		UClass* FactoryClass = LoadClass<UFactory>(nullptr, InInfo.FactoryPath);
		if (FactoryClass == nullptr)
		{
			return nullptr;
		}
		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), FactoryClass);
		UClass* AssetClass = InInfo.ClassOverridePath ? LoadClass<UObject>(nullptr, InInfo.ClassOverridePath) : Factory->GetSupportedClass();
		if (AssetClass == nullptr)
		{
			return nullptr;
		}
		UObject* Asset = UAFTestsUtilities::CreateFactoryObject(Factory, AssetClass, InName);
		if (Asset)
		{
			// AssetTools registers new assets; the workspace outliner refreshes from asset registry updates
			FAssetRegistryModule::AssetCreated(Asset);
			CreatedAssets.Add(Asset);
		}
		return Asset;
	}

	static UUAFSystem* CreateSystem(const FString& InName = FString())
	{
		return Cast<UUAFSystem>(CreateAsset(WorkspaceAssetTypes[0], InName));
	}

	static UUAFSharedVariables* CreateSharedVariables(const FString& InName = FString())
	{
		return Cast<UUAFSharedVariables>(CreateAsset(WorkspaceAssetTypes[1], InName));
	}

	static UEdGraph* GetMainEdGraph(UUAFRigVMAsset* InAsset)
	{
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		if (ClientHost == nullptr)
		{
			return nullptr;
		}
		URigVMController* Controller = ClientHost->GetControllerByName(TEXT("RigVMGraph"));
		return Controller ? Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(Controller->GetGraph())) : nullptr;
	}

	static int32 CountVariableNodes(UUAFRigVMAsset* InAsset, FName InVariableName)
	{
		int32 Count = 0;
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		URigVMController* Controller = ClientHost ? ClientHost->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
		if (Controller == nullptr)
		{
			return 0;
		}
		for (URigVMNode* Node : Controller->GetGraph()->GetNodes())
		{
			if (const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node))
			{
				if (VariableNode->GetVariableName() == InVariableName)
				{
					++Count;
				}
			}
		}
		return Count;
	}

	// Editor access

	static IAssetEditorInstance* FindEditor(UObject* InAsset)
	{
		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		return Subsystem ? Subsystem->FindEditorForAsset(InAsset, false) : nullptr;
	}

	static UE::Workspace::IWorkspaceEditor* FindWorkspaceEditor(UObject* InAsset)
	{
		IAssetEditorInstance* Instance = FindEditor(InAsset);
		if (Instance && Instance->GetEditorName() == UE::Workspace::IWorkspaceEditor::GetWorkspaceEditorToolkitName())
		{
			return static_cast<UE::Workspace::IWorkspaceEditor*>(Instance);
		}
		return nullptr;
	}

	static bool DocumentBelongsTo(const UObject* InDocument, const UObject* InAsset)
	{
		return InDocument && InAsset && (InDocument == InAsset || InDocument->IsIn(InAsset));
	}

	// Slate helpers

	// Widget type names come from the SNew argument, so they may be namespace-qualified ("UE::UAF::Editor::SCommonOutliner")
	static TSharedPtr<SWidget> FindWidgetOfType(const TSharedRef<SWidget>& InRoot, FName InType, int32 InDepth = 0)
	{
		const FString TypeName = InRoot->GetType().ToString();
		if (TypeName == InType.ToString() || TypeName.EndsWith(TEXT("::") + InType.ToString()))
		{
			return InRoot;
		}
		if (InDepth > 64)
		{
			return nullptr;
		}
		FChildren* Children = InRoot->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (TSharedPtr<SWidget> Found = FindWidgetOfType(Children->GetChildAt(Index), InType, InDepth + 1))
			{
				return Found;
			}
		}
		return nullptr;
	}

	static TSharedPtr<SDockTab> FindLiveTab(UE::Workspace::IWorkspaceEditor* InEditor, FName InTabId)
	{
		return InEditor && InEditor->GetTabManager().IsValid() ? InEditor->GetTabManager()->FindExistingLiveTab(FTabId(InTabId)) : nullptr;
	}

	static TSharedPtr<SDockTab> InvokeTab(UE::Workspace::IWorkspaceEditor* InEditor, FName InTabId)
	{
		return InEditor && InEditor->GetTabManager().IsValid() ? InEditor->GetTabManager()->TryInvokeTab(FTabId(InTabId)) : nullptr;
	}

	static void TickWidget(const TSharedPtr<SWidget>& InWidget, int32 InTimes = 3)
	{
		if (!InWidget.IsValid())
		{
			return;
		}
		const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1024.0, 1024.0), FSlateLayoutTransform());
		for (int32 Index = 0; Index < InTimes; ++Index)
		{
			InWidget->Tick(Geometry, FSlateApplication::Get().GetCurrentTime(), 0.033f);
		}
	}

	// Ticks every outliner widget inside a tab (in -nullrhi nothing paints, so Slate never ticks them on its own)
	static void TickOutlinersInTab(UE::Workspace::IWorkspaceEditor* InEditor, FName InTabId)
	{
		TSharedPtr<SDockTab> Tab = FindLiveTab(InEditor, InTabId);
		if (!Tab.IsValid())
		{
			return;
		}
		TArray<TSharedRef<SWidget>> Stack = { Tab->GetContent() };
		while (Stack.Num() > 0)
		{
			TSharedRef<SWidget> Widget = Stack.Pop();
			if (Widget->GetType().ToString().Contains(TEXT("Outliner")))
			{
				TickWidget(Widget);
			}
			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				Stack.Add(Children->GetChildAt(Index));
			}
		}
	}

	// The variables outliner inside the workspace editor's Variables tab
	static TSharedPtr<SSceneOutliner> FindVariablesOutliner(UE::Workspace::IWorkspaceEditor* InEditor)
	{
		TSharedPtr<SDockTab> Tab = FindLiveTab(InEditor, TEXT("VariablesTab"));
		if (!Tab.IsValid())
		{
			Tab = InvokeTab(InEditor, TEXT("VariablesTab"));
		}
		if (!Tab.IsValid())
		{
			return nullptr;
		}
		TSharedPtr<SWidget> Widget = FindWidgetOfType(Tab->GetContent(), TEXT("SCommonOutliner"));
		return StaticCastSharedPtr<SSceneOutliner>(Widget);
	}

	static void CollectOutlinerItems(const FSceneOutlinerTreeItemPtr& InItem, TArray<FSceneOutlinerTreeItemPtr>& OutItems)
	{
		if (!InItem.IsValid())
		{
			return;
		}
		OutItems.Add(InItem);
		for (const TWeakPtr<ISceneOutlinerTreeItem>& Child : InItem->GetChildren())
		{
			CollectOutlinerItems(Child.Pin(), OutItems);
		}
	}

	static TArray<FSceneOutlinerTreeItemPtr> GetOutlinerItems(const TSharedPtr<SSceneOutliner>& InOutliner)
	{
		TArray<FSceneOutlinerTreeItemPtr> Items;
		if (InOutliner.IsValid())
		{
			TickWidget(InOutliner);
			for (const FSceneOutlinerTreeItemPtr& Root : InOutliner->GetTree().GetRootItems())
			{
				CollectOutlinerItems(Root, Items);
			}
		}
		return Items;
	}

	static FSceneOutlinerTreeItemPtr FindOutlinerItem(const TArray<FSceneOutlinerTreeItemPtr>& InItems, const FString& InDisplay)
	{
		for (const FSceneOutlinerTreeItemPtr& Item : InItems)
		{
			if (Item->GetDisplayString() == InDisplay)
			{
				return Item;
			}
		}
		return nullptr;
	}

	static FString DescribeItems(const TArray<FSceneOutlinerTreeItemPtr>& InItems)
	{
		TArray<FString> Names;
		for (const FSceneOutlinerTreeItemPtr& Item : InItems)
		{
			const FSceneOutlinerTreeItemPtr Parent = Item->GetParent();
			Names.Add(Parent.IsValid() ? Parent->GetDisplayString() + TEXT("/") + Item->GetDisplayString() : Item->GetDisplayString());
		}
		return FString::Join(Names, TEXT(", "));
	}

	static TSharedPtr<FUICommandInfo> FindCommand(const TCHAR* InContext, const TCHAR* InName)
	{
		return FInputBindingManager::Get().FindCommandInContext(InContext, InName);
	}

	// Executes a command bound in a widget's private command list: gives the command a unique temporary chord, sends that
	// key to the widget's OnKeyDown, then restores the command's original chord. Returns true when the action executed
	// (the command list only reports handled when CanExecute passed and the action ran).
	static bool ExecuteCommandOnWidget(const TSharedPtr<SWidget>& InWidget, const TSharedPtr<FUICommandInfo>& InCommand)
	{
		if (!InWidget.IsValid() || !InCommand.IsValid())
		{
			return false;
		}
		const FInputChord TemporaryChord(EKeys::F12, EModifierKey::Control | EModifierKey::Alt | EModifierKey::Shift);
		const FInputChord PreviousChord = *InCommand->GetActiveChord(EMultipleKeyBindingIndex::Primary);
		InCommand->SetActiveChord(TemporaryChord, EMultipleKeyBindingIndex::Primary);

		const FModifierKeysState Modifiers(true, false, true, false, true, false, false, false, false);
		const uint32 UserIndex = 0;
		const FKeyEvent KeyEvent(EKeys::F12, Modifiers, UserIndex, false, 0, 0);
		const FReply Reply = InWidget->OnKeyDown(FGeometry(), KeyEvent);

		if (PreviousChord.IsValidChord())
		{
			InCommand->SetActiveChord(PreviousChord, EMultipleKeyBindingIndex::Primary);
		}
		else
		{
			InCommand->RemoveActiveChord(EMultipleKeyBindingIndex::Primary);
		}
		return Reply.IsEventHandled();
	}

	// Read access to the results of an SFindInGraph search (ItemsFound is protected; no instance of this type is created).
	// Naming the member through the derived class yields a pointer-to-member of SFindInGraph, which is then applied to the
	// widget itself, so no object is ever treated as a type it is not.
	struct FFindResultsAccess : public SFindInGraph
	{
		static const TArray<TSharedPtr<FFindInGraphResult>>& Results(const SFindInGraph& InWidget)
		{
			return InWidget.*(&FFindResultsAccess::ItemsFound);
		}
	};

	// Write access to the UAF find widget's scope (CurrentSearchScope is protected; SetSearchScope is not exported).
	// Same pointer-to-member access as FFindResultsAccess; no instance of this type is created.
	struct FUAFFindScopeAccess : public UE::UAF::Editor::SFindInAnimNextRigVMAsset
	{
		static void SetScope(UE::UAF::Editor::SFindInAnimNextRigVMAsset& InWidget, ESearchScope InScope)
		{
			InWidget.*(&FUAFFindScopeAccess::CurrentSearchScope) = InScope;
		}
	};

	static void CollectLeafResults(const TSharedPtr<FFindInGraphResult>& InResult, TArray<TSharedPtr<FFindInGraphResult>>& OutLeaves)
	{
		if (!InResult.IsValid())
		{
			return;
		}
		if (!InResult->IsGroup() && InResult->Children.Num() == 0)
		{
			OutLeaves.Add(InResult);
		}
		for (const TSharedPtr<FFindInGraphResult>& Child : InResult->Children)
		{
			CollectLeafResults(Child, OutLeaves);
		}
	}

	// Leaf hits (graph nodes) of a find search, with the asset each belongs to
	static TArray<TSharedPtr<FFindInGraphResult>> RunFind(UE::UAF::Editor::SFindInAnimNextRigVMAsset& InFind, const FString& InSearch, TOptional<ESearchScope> InScope = TOptional<ESearchScope>())
	{
		if (InScope.IsSet())
		{
			FUAFFindScopeAccess::SetScope(InFind, InScope.GetValue());
		}
		InFind.SearchForString(InSearch);
		TArray<TSharedPtr<FFindInGraphResult>> Leaves;
		for (const TSharedPtr<FFindInGraphResult>& Root : FFindResultsAccess::Results(InFind))
		{
			CollectLeafResults(Root, Leaves);
		}
		return Leaves;
	}

	static TSet<const UUAFRigVMAsset*> AssetsOfResults(const TArray<TSharedPtr<FFindInGraphResult>>& InResults)
	{
		TSet<const UUAFRigVMAsset*> Assets;
		for (const TSharedPtr<FFindInGraphResult>& Result : InResults)
		{
			if (const UEdGraphNode* Node = Result->GraphNode.Get())
			{
				Assets.Add(Node->GetTypedOuter<UUAFRigVMAsset>());
			}
		}
		return Assets;
	}

TEST_CLASS(FUAFEditorTests, "Animation.UAF.Coverage.Editor")
{
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	TArray<TWeakObjectPtr<UObject>> OpenedAssets;

	// These tests create trait-based content.
	// a.UAF.AnimGraph.HideTraitNodes blocks trait-based content by default.
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> AllowTraitNodes;

	BEFORE_EACH()
	{
		AllowTraitNodes.Emplace(false);
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
		// Restricted Verse glue ensure on first System workspace open in AnimSandbox (see UUAFTestBlueprintLibrary)
		UUAFTestBlueprintLibrary::IgnoreVerseTypeAdapterEnsure();
	}

	AFTER_EACH()
	{
		for (const TWeakObjectPtr<UObject>& Asset : OpenedAssets)
		{
			if (UObject* Object = Asset.Get())
			{
				AssetEditorSubsystem->CloseAllEditorsForAsset(Object);
			}
		}
		OpenedAssets.Reset();

		// Reverse creation order, so importers go before the Shared Variables they import. Assets a test already deleted are skipped.
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Object = CreatedAssets[Index].Get())
			{
				ObjectTools::DeleteSingleObject(Object, /*bPerformReferenceCheck*/ false);
			}
		}
		CreatedAssets.Reset();

		// Without the reference check DeleteSingleObject leaves the undo buffer alone, so its records still reference the
		// deleted assets. Reset it (and collect) last: editors are closed and assets deleted, nothing can undo into them.
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		AllowTraitNodes.Reset();
	}

	bool Open(UObject* InAsset)
	{
		OpenedAssets.Add(InAsset);
		return AssetEditorSubsystem->OpenEditorForAsset(InAsset);
	}

	// CovID: G1-102 - Animation Framework Add menu contents (asset definitions, display names, colors)
	// CovID: G1-118 - Asset definitions per class (category under Animation Framework, color, class; entry definitions not in the menu)
	TEST_METHOD(AssetDefinitions_UserFacingTypesAreUnderAnimationFramework)
	{
		struct FDefinitionExpectation
		{
			const TCHAR* DefinitionClass;
			const TCHAR* DisplayName;
			bool bInAnimationFramework;
		};
		static const FDefinitionExpectation Expectations[] =
		{
			{ TEXT("AssetDefinition_AnimNextModule"),                  TEXT("UAF System"),             true },
			{ TEXT("AssetDefinition_AnimNextSharedVariables"),         TEXT("UAF Shared Variables"),   true },
			{ TEXT("AssetDefinition_AnimNextStateTree"),               TEXT("UAF State Tree"),         true },
			{ TEXT("AssetDefinition_UAFAnimChooserTable"),             TEXT("UAF Anim Chooser Table"), true },
			{ TEXT("AssetDefinition_UAFAnimTree"),                     TEXT("UAF Anim Tree"),          true },
			{ TEXT("AssetDefinition_UAFLayerStack"),                   TEXT("UAF Layer Stack"),        true },
			{ TEXT("AssetDefinition_UAFBlendMask"),                    TEXT("UAF Blend Mask"),         true },
			{ TEXT("AssetDefinition_UAFBlendProfile"),                 TEXT("UAF Blend Profile"),      true },
			{ TEXT("AssetDefinition_UAFNotifyHandler"),                TEXT("UAF Notify Handler"),     true },
			{ TEXT("AssetDefinition_AnimNextAnimationGraph"),          TEXT("UAF Animation Graph"),    true },
			{ TEXT("AssetDefinition_AbstractSkeletonSetBinding"),      TEXT("UAF Set Binding"),        true },
			{ TEXT("AssetDefinition_AbstractSkeletonSetCollection"),   TEXT("UAF Set Collection"),     true },
			{ TEXT("AssetDefinition_AbstractSkeletonLabelBinding"),    TEXT("UAF Label Binding"),      true },
			{ TEXT("AssetDefinition_AbstractSkeletonLabelCollection"), TEXT("UAF Label Collection"),   true },
			// Entry definitions describe sub-objects shown in the workspace; they must not appear under Animation Framework
			{ TEXT("AssetDefinition_AnimNextVariableEntry"),           TEXT("Variable"),               false },
			{ TEXT("AssetDefinition_AnimNextEventGraphEntry"),         TEXT("Event Graph"),            false },
			{ TEXT("AssetDefinition_AnimNextSharedVariablesEntry"),    TEXT("Shared Variables"),       false },
			{ TEXT("AssetDefinition_AnimNextAnimationGraphEntry"),     TEXT("Animation Graph"),        false },
		};

		TMap<FString, const UAssetDefinition*> DefinitionsByClass;
		for (const TObjectPtr<UAssetDefinition>& Definition : UAssetDefinitionRegistry::Get()->GetAllAssetDefinitions())
		{
			if (Definition)
			{
				DefinitionsByClass.Add(Definition->GetClass()->GetName(), Definition.Get());
			}
		}

		const FAssetCategoryPath& AnimationCategory = EAssetCategoryPaths::Animation;
		TArray<FString> Failures;
		for (const FDefinitionExpectation& Expectation : Expectations)
		{
			const UAssetDefinition* const* Found = DefinitionsByClass.Find(Expectation.DefinitionClass);
			if (Found == nullptr)
			{
				Failures.Add(FString::Printf(TEXT("%s is not registered"), Expectation.DefinitionClass));
				continue;
			}
			const UAssetDefinition* Definition = *Found;

			const FString DisplayName = Definition->GetAssetDisplayName().ToString();
			if (DisplayName != Expectation.DisplayName)
			{
				Failures.Add(FString::Printf(TEXT("%s display name '%s', expected '%s'"), Expectation.DefinitionClass, *DisplayName, Expectation.DisplayName));
			}

			if (Definition->GetAssetClass().LoadSynchronous() == nullptr)
			{
				Failures.Add(FString::Printf(TEXT("%s has no asset class"), Expectation.DefinitionClass));
			}

			const FLinearColor Color = Definition->GetAssetColor();
			if (Color.A <= 0.0f || (Color.R <= 0.0f && Color.G <= 0.0f && Color.B <= 0.0f))
			{
				Failures.Add(FString::Printf(TEXT("%s has no asset color (%s)"), Expectation.DefinitionClass, *Color.ToString()));
			}

			bool bInAnimationFramework = false;
			for (const FAssetCategoryPath& Category : Definition->GetAssetCategories())
			{
				if (Category.GetCategory() == AnimationCategory.GetCategory() && Category.GetSubCategoryText().ToString() == TEXT("Animation Framework"))
				{
					bInAnimationFramework = true;
				}
			}
			if (bInAnimationFramework != Expectation.bInAnimationFramework)
			{
				Failures.Add(FString::Printf(TEXT("%s %s under Animation > Animation Framework"), Expectation.DefinitionClass,
					Expectation.bInAnimationFramework ? TEXT("is not") : TEXT("should not be")));
			}
		}
		ASSERT_THAT(IsTrue(Failures.IsEmpty(), FString::Join(Failures, TEXT("\n"))));
	}

	// CovID: G1-146 - Double-click opens workspace editor rooted on the asset with the asset's document focused
	// CovID: G1-118 - Asset definitions open the correct editor (no null editors) for a fresh asset of every type
	TEST_METHOD(OpenEachAssetType_OpensExpectedEditor)
	{
		struct FOpened
		{
			FString Label;
			TWeakObjectPtr<UObject> Asset;
			bool bWorkspace = false;
		};
		TSharedRef<TArray<FOpened>> Opened = MakeShared<TArray<FOpened>>();
		TSharedRef<TArray<FString>> Failures = MakeShared<TArray<FString>>();

		TestCommandBuilder
			.Do(TEXT("Create and open one asset of every type"), [this, Opened, Failures]()
			{
				auto OpenType = [this, Opened, Failures](const FAssetTypeInfo& Info, bool bWorkspace)
				{
					UObject* Asset = CreateAsset(Info);
					if (Asset == nullptr)
					{
						Failures->Add(FString::Printf(TEXT("%s: factory %s created nothing"), Info.Label, Info.FactoryPath));
						return;
					}
					if (!Open(Asset))
					{
						Failures->Add(FString::Printf(TEXT("%s: OpenEditorForAsset returned false"), Info.Label));
						return;
					}
					Opened->Add({ Info.Label, Asset, bWorkspace });
				};
				for (const FAssetTypeInfo& Info : WorkspaceAssetTypes)
				{
					OpenType(Info, true);
				}
				for (const FAssetTypeInfo& Info : StandaloneAssetTypes)
				{
					OpenType(Info, false);
				}
			})
			.Until(TEXT("Every workspace editor has focused a document"), [this, Opened]()
			{
				for (const FOpened& Entry : *Opened)
				{
					if (Entry.bWorkspace)
					{
						UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(Entry.Asset.Get());
						if (Editor == nullptr || Editor->GetFocusedWorkspaceDocument().GetObject() == nullptr)
						{
							return false;
						}
					}
				}
				return true;
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Each asset has an editor; workspace types are rooted on the asset"), [this, Opened, Failures]()
			{
				for (const FOpened& Entry : *Opened)
				{
					UObject* Asset = Entry.Asset.Get();
					IAssetEditorInstance* Instance = FindEditor(Asset);
					if (Instance == nullptr)
					{
						Failures->Add(FString::Printf(TEXT("%s: no editor open after OpenEditorForAsset"), *Entry.Label));
						continue;
					}
					const FName EditorName = Instance->GetEditorName();
					if (!Entry.bWorkspace)
					{
						if (EditorName == UE::Workspace::IWorkspaceEditor::GetWorkspaceEditorToolkitName())
						{
							Failures->Add(FString::Printf(TEXT("%s: unexpectedly opened in the workspace editor"), *Entry.Label));
						}
						continue;
					}
					if (EditorName != UE::Workspace::IWorkspaceEditor::GetWorkspaceEditorToolkitName())
					{
						Failures->Add(FString::Printf(TEXT("%s: opened in '%s', expected the UAF Workspace editor"), *Entry.Label, *EditorName.ToString()));
						continue;
					}
					UE::Workspace::IWorkspaceEditor* Editor = static_cast<UE::Workspace::IWorkspaceEditor*>(Instance);
					TArray<UObject*> OpenedObjects;
					Editor->GetOpenedAssets(OpenedObjects);
					if (!OpenedObjects.Contains(Asset))
					{
						Failures->Add(FString::Printf(TEXT("%s: workspace editor does not list the asset as opened"), *Entry.Label));
					}
					const UObject* Document = Editor->GetFocusedWorkspaceDocument().GetObject();
					if (!DocumentBelongsTo(Document, Asset))
					{
						Failures->Add(FString::Printf(TEXT("%s: focused document '%s' is not the asset or one of its sub-objects"), *Entry.Label, *GetPathNameSafe(Document)));
					}
				}
				ASSERT_THAT(IsTrue(Failures->IsEmpty(), FString::Join(*Failures, TEXT("\n"))));
			});
	}

	// CovID: G1-185 - Editor UI smoke: every UAF workspace tab invokes, has content and closes, for each asset type;
	// toolkit commands (Compile, Find, Find and Replace) are mapped and execute, and all UAF UI commands are registered
	TEST_METHOD(WorkspaceTabsAndToolkitCommands_Smoke)
	{
		TSharedRef<TArray<TWeakObjectPtr<UObject>>> Assets = MakeShared<TArray<TWeakObjectPtr<UObject>>>();
		TSharedRef<TArray<FString>> Failures = MakeShared<TArray<FString>>();

		TestCommandBuilder
			.Do(TEXT("UAF UI commands are registered"), [this, Failures]()
			{
				struct FCommandId { const TCHAR* Context; const TCHAR* Name; const TCHAR* Label; };
				static const FCommandId Commands[] =
				{
					{ TEXT("UAFRigVMAssetCommand"), TEXT("FindInAnimNextRigVMAsset"), TEXT("FindInUAFRigVMAsset") },
					{ TEXT("UAFRigVMAssetCommand"), TEXT("FindAndReplaceInAnimNextRigVMAsset"), TEXT("FindAndReplaceInUAFRigVMAsset") },
					{ TEXT("UAFRigVMAssetCommand"), TEXT("OpenUAFBrowser"), TEXT("OpenUAFBrowser") },
					{ TEXT("Outliner"), TEXT("SaveAsset"), TEXT("Save Asset") },
					{ TEXT("Outliner"), TEXT("FindReferences"), TEXT("Find References") },
					{ TEXT("Outliner"), TEXT("ReplaceReferencesInProject"), TEXT("In Project") },
					{ TEXT("Outliner"), TEXT("ReplaceReferencesInWorkspace"), TEXT("In Workspace") },
					{ TEXT("Outliner"), TEXT("ReplaceReferencesInAsset"), TEXT("In Asset") },
					{ TEXT("Outliner"), TEXT("MakeEntryPublic"), TEXT("Sets Entry to Public") },
					{ TEXT("Outliner"), TEXT("MakeEntryPrivate"), TEXT("Sets Entry to Private") },
					{ TEXT("Outliner"), TEXT("OpenInNewTab"), TEXT("Open in New Tab") },
					{ TEXT("Outliner"), TEXT("ExpandEntries"), TEXT("Expand Entries") },
					{ TEXT("Outliner"), TEXT("CollapseEntries"), TEXT("Collapse Entries") },
					{ TEXT("Outliner"), TEXT("ExpandAllEntries"), TEXT("Expand All") },
					{ TEXT("Outliner"), TEXT("CollapseAllEntries"), TEXT("Collapse All") },
					{ TEXT("Outliner"), TEXT("CollapseEntriesExceptSelected"), TEXT("Collapse All Except Selected") },
					{ TEXT("AnimNextRigVM"), TEXT("Compile"), TEXT("Compile") },
					{ TEXT("AnimNextRigVM"), TEXT("AutoCompile"), TEXT("Auto Compile") },
					{ TEXT("SetBindingEditorCommands"), TEXT("UnbindSelection"), TEXT("Unbind Selection") },
					{ TEXT("SetBindingEditorCommands"), TEXT("SelectWithChildren"), TEXT("Select With Children") },
					{ TEXT("VariablesOutliner"), TEXT("AddNewVariable"), TEXT("Add Variable") },
					{ TEXT("VariablesOutliner"), TEXT("AddNewVariables"), TEXT("Add Variable(s)") },
					{ TEXT("VariablesOutliner"), TEXT("CreateSharedVariablesAssets"), TEXT("Create Shared Variables") },
					{ TEXT("UAF"), TEXT("OverrideVariable"), TEXT("Override Variable") },
					{ TEXT("UAF"), TEXT("ResetPropertyToDefault"), TEXT("Reset to Default") },
					{ TEXT("UAF"), TEXT("ClearOverride"), TEXT("Clear Override") },
				};
				for (const FCommandId& Command : Commands)
				{
					const TSharedPtr<FUICommandInfo> Info = FindCommand(Command.Context, Command.Name);
					if (!Info.IsValid())
					{
						Failures->Add(FString::Printf(TEXT("Command %s.%s is not registered"), Command.Context, Command.Name));
					}
					else if (Info->GetLabel().ToString() != Command.Label)
					{
						Failures->Add(FString::Printf(TEXT("Command %s.%s label '%s', expected '%s'"), Command.Context, Command.Name, *Info->GetLabel().ToString(), Command.Label));
					}
				}
			})
			.Then(TEXT("Open one asset of each workspace type"), [this, Assets, Failures]()
			{
				for (const FAssetTypeInfo& Info : WorkspaceAssetTypes)
				{
					UObject* Asset = CreateAsset(Info);
					if (Asset == nullptr || !Open(Asset))
					{
						Failures->Add(FString::Printf(TEXT("%s: could not create/open"), Info.Label));
						continue;
					}
					Assets->Add(Asset);
				}
			})
			.Until(TEXT("Workspace editors have focused documents"), [this, Assets]()
			{
				for (const TWeakObjectPtr<UObject>& Asset : *Assets)
				{
					UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(Asset.Get());
					if (Editor == nullptr || Editor->GetFocusedWorkspaceDocument().GetObject() == nullptr)
					{
						return false;
					}
				}
				return true;
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Invoke every UAF tab; run toolkit commands"), [this, Assets, Failures]()
			{
				TArray<FName> TabIds = { TEXT("VariablesTab"), TEXT("FunctionsTab"), TEXT("FindTab"), TEXT("FindAndReplaceTab"),
					TEXT("CompilerResultsTab"), TEXT("VariableWatch"), FBaseAssetToolkit::DetailsTabID, TEXT("WorkspaceView") };
				const IConsoleVariable* BrowserCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.EnableUAFBrowser"));
				if (BrowserCVar && BrowserCVar->GetBool())
				{
					TabIds.Add(TEXT("UAFBrowserDockedTab"));
				}

				const TSharedPtr<FUICommandInfo> CompileCommand = FindCommand(TEXT("AnimNextRigVM"), TEXT("Compile"));
				const TSharedPtr<FUICommandInfo> FindCommandInfo = FindCommand(TEXT("UAFRigVMAssetCommand"), TEXT("FindInAnimNextRigVMAsset"));
				const TSharedPtr<FUICommandInfo> FindReplaceCommand = FindCommand(TEXT("UAFRigVMAssetCommand"), TEXT("FindAndReplaceInAnimNextRigVMAsset"));

				// Assets whose focused document was a RigVM graph, so the Find / Find and Replace checks ran for them
				int32 FindCheckedCount = 0;
				bool bSystemFindChecked = false;

				for (const TWeakObjectPtr<UObject>& WeakAsset : *Assets)
				{
					UObject* Asset = WeakAsset.Get();
					if (Asset == nullptr)
					{
						Failures->Add(TEXT("<gc'd>: asset was garbage collected before its tabs could be checked"));
						continue;
					}
					const FString Label = Asset->GetClass()->GetName();
					UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(Asset);
					if (Editor == nullptr)
					{
						Failures->Add(FString::Printf(TEXT("%s: no workspace editor"), *Label));
						continue;
					}
					for (const FName& TabId : TabIds)
					{
						TSharedPtr<SDockTab> Tab = InvokeTab(Editor, TabId);
						if (!Tab.IsValid())
						{
							Failures->Add(FString::Printf(TEXT("%s: TryInvokeTab(%s) returned no tab"), *Label, *TabId.ToString()));
							continue;
						}
						if (Tab->GetContent() == SNullWidget::NullWidget)
						{
							Failures->Add(FString::Printf(TEXT("%s: tab %s has no content"), *Label, *TabId.ToString()));
						}
						if (TabId != TEXT("WorkspaceView") && TabId != FBaseAssetToolkit::DetailsTabID)
						{
							Tab->RequestCloseTab();
						}
					}

					const TSharedRef<FUICommandList> Commands = Editor->GetToolkitCommands();
					if (!Commands->IsActionMapped(CompileCommand))
					{
						Failures->Add(FString::Printf(TEXT("%s: Compile is not mapped on the toolkit"), *Label));
					}
					else if (Asset != nullptr && Asset->IsA<UUAFRigVMAsset>() && !Commands->TryExecuteAction(CompileCommand.ToSharedRef()))
					{
						Failures->Add(FString::Printf(TEXT("%s: Compile did not execute"), *Label));
					}

					// Find / Find and Replace are mapped when a RigVM graph document is made (AnimNextEditorModule.cpp
					// OnMakeDocumentWidget), so only graph-document assets have them
					const bool bHasGraphDocument = Editor->GetFocusedWorkspaceDocument().GetTypedObject<URigVMEdGraph>() != nullptr;
					UE_LOGF(LogUAFCoverage, Display, "[UAFCov] %ls focused document %ls; Find mapped=%d", *Label,
						*GetPathNameSafe(Editor->GetFocusedWorkspaceDocument().GetObject()), Commands->IsActionMapped(FindCommandInfo) ? 1 : 0);
					if (bHasGraphDocument)
					{
						++FindCheckedCount;
						bSystemFindChecked |= Asset->IsA<UUAFSystem>();
						if (!FindCommandInfo.IsValid() || !Commands->TryExecuteAction(FindCommandInfo.ToSharedRef()))
						{
							Failures->Add(FString::Printf(TEXT("%s: Find command not mapped/executable"), *Label));
						}
						else if (!FindLiveTab(Editor, TEXT("FindTab")).IsValid())
						{
							Failures->Add(FString::Printf(TEXT("%s: Find command did not open the Find tab"), *Label));
						}
						if (!FindReplaceCommand.IsValid() || !Commands->TryExecuteAction(FindReplaceCommand.ToSharedRef()))
						{
							Failures->Add(FString::Printf(TEXT("%s: Find and Replace command not mapped/executable"), *Label));
						}
						else if (!FindLiveTab(Editor, TEXT("FindAndReplaceTab")).IsValid())
						{
							Failures->Add(FString::Printf(TEXT("%s: Find and Replace command did not open its tab"), *Label));
						}
					}
				}
				UE_LOGF(LogUAFCoverage, Display, "[UAFCov] Find / Find and Replace checked on %d of %d assets", FindCheckedCount, Assets->Num());
				if (!bSystemFindChecked)
				{
					Failures->Add(TEXT("System: focused document is not a RigVM graph, so Find / Find and Replace were never checked"));
				}
				ASSERT_THAT(IsTrue(Failures->IsEmpty(), FString::Join(*Failures, TEXT("\n"))));
			});
	}

	// CovID: G1-148 - Multi-asset workspace: an imported asset opens as a document in the same workspace window; dirty state is per asset
	TEST_METHOD(MultiAssetWorkspace_ImportedAssetOpensInSameEditor_DirtyPerAsset)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSharedVariables>> Shared = MakeShared<TWeakObjectPtr<UUAFSharedVariables>>();

		TestCommandBuilder
			.Do(TEXT("System importing a Shared Variables asset, opened in the workspace"), [this, System, Shared]()
			{
				*Shared = CreateSharedVariables(TEXT("SV_CovMulti"));
				*System = CreateSystem(TEXT("SYS_CovMulti"));
				ASSERT_THAT(IsNotNull(Shared->Get()));
				ASSERT_THAT(IsNotNull(System->Get()));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared->Get(), FAnimNextParamType::GetType<float>(), TEXT("SharedSpeed"), TEXT("1.0"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System->Get(), Shared->Get())));
				OpenedAssets.Add(Shared->Get());
				ASSERT_THAT(IsTrue(Open(System->Get())));
			})
			.Until(TEXT("Workspace focused"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && Editor->GetFocusedWorkspaceDocument().GetObject() != nullptr;
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Open the imported SV inside the same workspace editor"), [this, System, Shared]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsNotNull(Editor));
				UObject* SharedObject = Shared->Get();
				Editor->OpenObjects(TConstArrayView<UObject*>(&SharedObject, 1));
			})
			.Until(TEXT("SV document focused in the same window"), [this, System, Shared]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && DocumentBelongsTo(Editor->GetFocusedWorkspaceDocument().GetObject(), Shared->Get());
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Both assets are opened in one editor; edits dirty only the edited package"), [this, System, Shared]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsNotNull(Editor));
				TArray<UObject*> OpenedObjects;
				Editor->GetOpenedAssets(OpenedObjects);
				ASSERT_THAT(IsTrue(OpenedObjects.Contains(System->Get()), TEXT("System should stay the workspace root")));
				{
					TArray<FAssetData> Hierarchy;
					Editor->GetAssets(Hierarchy, true);
					TArray<FString> Paths;
					for (const FAssetData& Data : Hierarchy)
					{
						Paths.Add(Data.GetSoftObjectPath().ToString());
					}
					UE_LOGF(LogUAFCoverage, Display, "[UAFCov] Multi-asset outliner hierarchy (SV imported before opening): %ls", *FString::Join(Paths, TEXT(", ")));
				}
				ASSERT_THAT(IsTrue(DocumentBelongsTo(Editor->GetFocusedWorkspaceDocument().GetObject(), Shared->Get()), TEXT("Imported SV should be the focused document of the System's workspace editor")));
				// No second editor window was spawned for the SV
				IAssetEditorInstance* SharedEditor = FindEditor(Shared->Get());
				ASSERT_THAT(IsTrue(SharedEditor == nullptr || SharedEditor == FindEditor(System->Get()), TEXT("SV must not open a separate editor")));

				UPackage* SystemPackage = System->Get()->GetPackage();
				UPackage* SharedPackage = Shared->Get()->GetPackage();
				SystemPackage->SetDirtyFlag(false);
				SharedPackage->SetDirtyFlag(false);

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared->Get(), FAnimNextParamType::GetType<int32>(), TEXT("SharedCount"), TEXT("3"))));
				ASSERT_THAT(IsTrue(SharedPackage->IsDirty(), TEXT("Editing the SV should dirty the SV package")));
				ASSERT_THAT(IsFalse(SystemPackage->IsDirty(), TEXT("Editing the SV should not dirty the System package")));

				SharedPackage->SetDirtyFlag(false);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System->Get(), FAnimNextParamType::GetType<bool>(), TEXT("SystemFlag"), TEXT("true"))));
				ASSERT_THAT(IsTrue(SystemPackage->IsDirty(), TEXT("Editing the System should dirty the System package")));
				ASSERT_THAT(IsFalse(SharedPackage->IsDirty(), TEXT("Editing the System should not dirty the SV package")));
			});
	}

	// CovID: G1-151 - Outliner contents: root plus imported Shared Variables; updates live when an import is added and removed
	TEST_METHOD(Outliner_ListsImportsAndUpdatesLive)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSharedVariables>> Shared = MakeShared<TWeakObjectPtr<UUAFSharedVariables>>();

		auto HierarchyContains = [](UE::Workspace::IWorkspaceEditor* InEditor, const UObject* InAsset)
		{
			TickOutlinersInTab(InEditor, TEXT("WorkspaceView"));
			TArray<FAssetData> Assets;
			InEditor->GetAssets(Assets, /*bIncludeAssetReferences*/ true);
			const FSoftObjectPath Path(InAsset);
			return Assets.ContainsByPredicate([&Path](const FAssetData& Data) { return Data.GetSoftObjectPath() == Path; });
		};

		TestCommandBuilder
			.Do(TEXT("Open a System with no imports"), [this, System, Shared]()
			{
				*Shared = CreateSharedVariables(TEXT("SV_CovOutliner"));
				*System = CreateSystem(TEXT("SYS_CovOutliner"));
				ASSERT_THAT(IsNotNull(System->Get()));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared->Get(), FAnimNextParamType::GetType<float>(), TEXT("OutlinerVar"), TEXT("1.0"))));
				ASSERT_THAT(IsTrue(Open(System->Get())));
			})
			.Until(TEXT("Outliner lists the root System"), [this, System, HierarchyContains]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && HierarchyContains(Editor, System->Get());
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("SV not listed before import; add the import"), [this, System, Shared, HierarchyContains]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsFalse(HierarchyContains(Editor, Shared->Get()), TEXT("SV listed before it was imported")));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System->Get(), Shared->Get())));
				// The editor's auto-compile after an edit updates the asset registry tags the outliner refreshes from
				UUAFRigVMAssetLibrary::RecompileVM(System->Get());
			})
			.Until(TEXT("Outliner lists the imported SV"), [this, System, Shared, HierarchyContains]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && HierarchyContains(Editor, Shared->Get());
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Log the outliner hierarchy"), [this, System]()
			{
				TArray<FAssetData> Assets;
				FindWorkspaceEditor(System->Get())->GetAssets(Assets, true);
				TArray<FString> Paths;
				for (const FAssetData& Data : Assets)
				{
					Paths.Add(Data.GetSoftObjectPath().ToString());
				}
				UE_LOGF(LogUAFCoverage, Display, "[UAFCov] Outliner hierarchy with the import: %ls", *FString::Join(Paths, TEXT(", ")));
			})
			.Then(TEXT("Remove the import"), [this, System]()
			{
				UUAFRigVMAssetEntry* SharedEntry = nullptr;
				for (UUAFRigVMAssetEntry* Entry : UUAFTestBlueprintLibrary::GetEntries(System->Get()))
				{
					if (Entry->IsA<UUAFSharedVariablesEntry>())
					{
						SharedEntry = Entry;
					}
				}
				ASSERT_THAT(IsNotNull(SharedEntry));
				ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::RemoveEntry(System->Get(), SharedEntry)));
				UUAFRigVMAssetLibrary::RecompileVM(System->Get());
			})
			.Until(TEXT("Outliner drops the SV"), [this, System, Shared, HierarchyContains]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && !HierarchyContains(Editor, Shared->Get()) && HierarchyContains(Editor, System->Get());
			}, FTimespan::FromSeconds(10));
	}

	// CovID: G1-154 - Variables tab lists the open asset's variables and every imported Shared Variables asset's, grouped by owner
	TEST_METHOD(VariablesTab_ListsOwnAndImportedGroupedByOwner)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();

		TestCommandBuilder
			.Do(TEXT("System with one own variable importing two SV assets"), [this, System]()
			{
				UUAFSharedVariables* SharedA = CreateSharedVariables(TEXT("SV_CovVarsA"));
				UUAFSharedVariables* SharedB = CreateSharedVariables(TEXT("SV_CovVarsB"));
				*System = CreateSystem(TEXT("SYS_CovVars"));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(SharedA, FAnimNextParamType::GetType<float>(), TEXT("CovSharedA"), TEXT("1.0"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(SharedB, FAnimNextParamType::GetType<int32>(), TEXT("CovSharedB"), TEXT("2"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System->Get(), FAnimNextParamType::GetType<bool>(), TEXT("CovOwnVar"), TEXT("true"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System->Get(), SharedA)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System->Get(), SharedB)));
				ASSERT_THAT(IsTrue(Open(System->Get())));
			})
			.Until(TEXT("Variables outliner lists all three variables"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				const TArray<FSceneOutlinerTreeItemPtr> Items = GetOutlinerItems(FindVariablesOutliner(Editor));
				return FindOutlinerItem(Items, TEXT("CovOwnVar")) && FindOutlinerItem(Items, TEXT("CovSharedA")) && FindOutlinerItem(Items, TEXT("CovSharedB"));
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Each variable sits under its owning asset"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				const TArray<FSceneOutlinerTreeItemPtr> Items = GetOutlinerItems(FindVariablesOutliner(Editor));
				const FString All = DescribeItems(Items);
				auto OwnerOf = [](const FSceneOutlinerTreeItemPtr& InItem) -> FString
				{
					// Walk up past category items to the owning asset row
					FSceneOutlinerTreeItemPtr Parent = InItem.IsValid() ? InItem->GetParent() : nullptr;
					FString Path;
					while (Parent.IsValid())
					{
						Path = Parent->GetDisplayString() + TEXT("/") + Path;
						Parent = Parent->GetParent();
					}
					return Path;
				};
				const FString OwnPath = OwnerOf(FindOutlinerItem(Items, TEXT("CovOwnVar")));
				const FString SharedAPath = OwnerOf(FindOutlinerItem(Items, TEXT("CovSharedA")));
				const FString SharedBPath = OwnerOf(FindOutlinerItem(Items, TEXT("CovSharedB")));
				ASSERT_THAT(IsTrue(OwnPath.Contains(TEXT("SYS_CovVars")), FString::Printf(TEXT("CovOwnVar owner path '%s' (items: %s)"), *OwnPath, *All)));
				ASSERT_THAT(IsTrue(SharedAPath.Contains(TEXT("SV_CovVarsA")), FString::Printf(TEXT("CovSharedA owner path '%s' (items: %s)"), *SharedAPath, *All)));
				ASSERT_THAT(IsTrue(SharedBPath.Contains(TEXT("SV_CovVarsB")), FString::Printf(TEXT("CovSharedB owner path '%s' (items: %s)"), *SharedBPath, *All)));
			});
	}

	// CovID: G1-159 - Find References on a variable (Variables tab command) lists every use; clicking a result jumps to its graph
	// CovID: G1-160 - Find scope: Asset vs Workspace (vs Project) return differently scoped results
	TEST_METHOD(FindReferences_ListsUsesAndScopes)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSystem>> OtherSystem = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSharedVariables>> Shared = MakeShared<TWeakObjectPtr<UUAFSharedVariables>>();
		static const FName VariableName(TEXT("CovInputAmount"));
		// The Asset-scope result clicked once the focus has been moved off the System graph
		TSharedRef<TSharedPtr<FFindInGraphResult>> ClickResult = MakeShared<TSharedPtr<FFindInGraphResult>>();

		TestCommandBuilder
			.Do(TEXT("SV variable read by two nodes in the System and by a node in a second System outside the workspace"), [this, System, OtherSystem, Shared]()
			{
				*Shared = CreateSharedVariables(TEXT("SV_CovFind"));
				*System = CreateSystem(TEXT("SYS_CovFind"));
				*OtherSystem = CreateSystem(TEXT("SYS_CovFindOther"));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared->Get(), FAnimNextParamType::GetType<float>(), VariableName.ToString(), TEXT("0.5"))));
				for (UUAFSystem* Host : { System->Get(), OtherSystem->Get() })
				{
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Host, Shared->Get())));
				}
				TArray<UEdGraphPin*> FromPins;
				for (int32 Index = 0; Index < 2; ++Index)
				{
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(System->Get()), Shared->Get(), VariableName.ToString(), FAnimNextParamType::GetType<float>(),
						FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 150.0f * Index))));
				}
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(OtherSystem->Get()), Shared->Get(), VariableName.ToString(), FAnimNextParamType::GetType<float>(),
					FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 0.0f))));
				ASSERT_THAT(IsTrue(CountVariableNodes(System->Get(), VariableName) == 2));
				ASSERT_THAT(IsTrue(Open(System->Get())));
			})
			.Until(TEXT("Variables outliner lists the SV variable"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return FindOutlinerItem(GetOutlinerItems(FindVariablesOutliner(Editor)), VariableName.ToString()).IsValid();
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Select the variable and run Find References"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				TSharedPtr<SSceneOutliner> Outliner = FindVariablesOutliner(Editor);
				FSceneOutlinerTreeItemPtr Item = FindOutlinerItem(GetOutlinerItems(Outliner), VariableName.ToString());
				ASSERT_THAT(IsTrue(Item.IsValid()));
				Outliner->SetItemSelection(Item, true, ESelectInfo::Direct);
				ASSERT_THAT(IsTrue(ExecuteCommandOnWidget(Outliner, FindCommand(TEXT("Outliner"), TEXT("FindReferences"))), TEXT("Find References did not execute on the selected variable")));
				ASSERT_THAT(IsTrue(FindLiveTab(Editor, TEXT("FindTab")).IsValid(), TEXT("Find References did not open the Find tab")));
			})
			.Then(TEXT("Find lists both uses in the System (workspace scope); scopes differ"), [this, System, OtherSystem, ClickResult]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				TSharedPtr<SDockTab> FindTab = FindLiveTab(Editor, TEXT("FindTab"));
				ASSERT_THAT(IsTrue(FindTab.IsValid()));
				UE::UAF::Editor::SFindInAnimNextRigVMAsset& Find = static_cast<UE::UAF::Editor::SFindInAnimNextRigVMAsset&>(FindTab->GetContent().Get());

				// What Find References produced (default scope: Workspace)
				TArray<TSharedPtr<FFindInGraphResult>> Leaves;
				for (const TSharedPtr<FFindInGraphResult>& Root : FFindResultsAccess::Results(Find))
				{
					CollectLeafResults(Root, Leaves);
				}
				const TSet<const UUAFRigVMAsset*> WorkspaceAssets = AssetsOfResults(Leaves);
				ASSERT_THAT(IsTrue(Leaves.Num() >= 2, FString::Printf(TEXT("Find References returned %d node hits, expected the 2 uses in the System"), Leaves.Num())));
				ASSERT_THAT(IsTrue(WorkspaceAssets.Contains(System->Get())));
				ASSERT_THAT(IsFalse(WorkspaceAssets.Contains(OtherSystem->Get()), TEXT("Workspace scope returned a hit from a System outside the workspace")));

				// Asset scope: only the focused asset
				const TArray<TSharedPtr<FFindInGraphResult>> AssetLeaves = RunFind(Find, VariableName.ToString(), ESearchScope::Asset);
				const TSet<const UUAFRigVMAsset*> AssetScopeAssets = AssetsOfResults(AssetLeaves);
				ASSERT_THAT(IsTrue(AssetScopeAssets.Num() == 1 && AssetScopeAssets.Contains(System->Get()),
					FString::Printf(TEXT("Asset scope returned hits from %d assets"), AssetScopeAssets.Num())));
				ASSERT_THAT(IsTrue(AssetLeaves.Num() == 2, FString::Printf(TEXT("Asset scope returned %d hits, expected 2"), AssetLeaves.Num())));
				*ClickResult = AssetLeaves[0];

				// Restore the default scope
				FUAFFindScopeAccess::SetScope(Find, ESearchScope::Workspace);
			})
			.Then(TEXT("Focus the imported SV document, away from the System graph"), [this, System, Shared]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsNotNull(Editor));
				UObject* SharedObject = Shared->Get();
				Editor->OpenObjects(TConstArrayView<UObject*>(&SharedObject, 1));
			})
			.Until(TEXT("SV document focused"), [this, System, Shared]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && DocumentBelongsTo(Editor->GetFocusedWorkspaceDocument().GetObject(), Shared->Get());
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Clicking a result jumps to the graph that owns the node"), [this, System, ClickResult]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsNotNull(Editor));
				ASSERT_THAT(IsTrue(ClickResult->IsValid()));
				const UEdGraphNode* Node = (*ClickResult)->GraphNode.Get();
				ASSERT_THAT(IsNotNull(Node));
				const UObject* FocusedBefore = Editor->GetFocusedWorkspaceDocument().GetObject();
				ASSERT_THAT(IsFalse(FocusedBefore == Node->GetGraph() || DocumentBelongsTo(Node, FocusedBefore),
					FString::Printf(TEXT("Before the click the focused document %s already owns the node"), *GetPathNameSafe(FocusedBefore))));

				(*ClickResult)->OnClick(TWeakPtr<FAssetEditorToolkit>(Editor->AsShared()));
				const UObject* Focused = Editor->GetFocusedWorkspaceDocument().GetObject();
				ASSERT_THAT(IsTrue(Focused != FocusedBefore, TEXT("Clicking the result did not change the focused document")));
				ASSERT_THAT(IsTrue(Focused == Node->GetGraph() || DocumentBelongsTo(Node, Focused),
					FString::Printf(TEXT("After clicking the result the focused document is %s, expected %s"), *GetPathNameSafe(Focused), *GetPathNameSafe(Node->GetGraph()))));
			});
	}

	// CovID: G1-162 - Replace In Asset / In Workspace / In Project from the Variables tab scope which assets the replace processor touches
	TEST_METHOD(ReplaceReferences_CommandsScopeTheProcessor)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSystem>> OtherSystem = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<TWeakObjectPtr<UUAFSharedVariables>> Shared = MakeShared<TWeakObjectPtr<UUAFSharedVariables>>();
		static const FName VariableName(TEXT("CovSpeed"));

		auto ProcessorFor = [](UE::Workspace::IWorkspaceEditor* InEditor) -> UAnimAssetFindReplaceProcessor*
		{
			TSharedPtr<SDockTab> Tab = FindLiveTab(InEditor, TEXT("FindAndReplaceTab"));
			if (!Tab.IsValid())
			{
				return nullptr;
			}
			return StaticCastSharedRef<IAnimAssetFindReplace>(Tab->GetContent())->GetCurrentProcessor();
		};

		TestCommandBuilder
			.Do(TEXT("SV variable used in the System (workspace) and in a second System (not in the workspace)"), [this, System, OtherSystem, Shared]()
			{
				*Shared = CreateSharedVariables(TEXT("SV_CovReplace"));
				*System = CreateSystem(TEXT("SYS_CovReplace"));
				*OtherSystem = CreateSystem(TEXT("SYS_CovReplaceOther"));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared->Get(), FAnimNextParamType::GetType<float>(), VariableName.ToString(), TEXT("2.0"))));
				TArray<UEdGraphPin*> FromPins;
				for (UUAFSystem* Host : { System->Get(), OtherSystem->Get() })
				{
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Host, Shared->Get())));
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(Host), Shared->Get(), VariableName.ToString(), FAnimNextParamType::GetType<float>(),
						FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 0.0f))));
				}
				ASSERT_THAT(IsTrue(Open(System->Get())));
			})
			.Until(TEXT("Variables outliner lists the variable"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return FindOutlinerItem(GetOutlinerItems(FindVariablesOutliner(Editor)), VariableName.ToString()).IsValid();
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Each Replace command scopes the processor to its assets"), [this, System, OtherSystem, Shared, ProcessorFor]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				TSharedPtr<SSceneOutliner> Outliner = FindVariablesOutliner(Editor);
				FSceneOutlinerTreeItemPtr Item = FindOutlinerItem(GetOutlinerItems(Outliner), VariableName.ToString());
				ASSERT_THAT(IsTrue(Item.IsValid()));
				Outliner->SetItemSelection(Item, true, ESelectInfo::Direct);

				const FAssetData InWorkspace(System->Get());
				const FAssetData OutOfWorkspace(OtherSystem->Get());

				struct FScopeCase { const TCHAR* Command; bool bOtherSystemIncluded; };
				const FScopeCase Cases[] =
				{
					{ TEXT("ReplaceReferencesInAsset"), false },
					{ TEXT("ReplaceReferencesInWorkspace"), false },
					{ TEXT("ReplaceReferencesInProject"), true },
				};
				for (const FScopeCase& Case : Cases)
				{
					ASSERT_THAT(IsTrue(ExecuteCommandOnWidget(Outliner, FindCommand(TEXT("Outliner"), Case.Command)), FString::Printf(TEXT("%s did not execute"), Case.Command)));
					UAnimAssetFindReplaceProcessor* Processor = ProcessorFor(Editor);
					ASSERT_THAT(IsNotNull(Processor, FString::Printf(TEXT("%s did not open Find and Replace with a processor"), Case.Command)));
					ASSERT_THAT(IsTrue(Processor->GetClass()->GetName() == TEXT("AnimNextAssetFindReplaceVariables"), FString::Printf(TEXT("%s processor is %s"), Case.Command, *Processor->GetClass()->GetName())));
					bool bOld = false;
					const bool bSystemFiltered = Processor->ShouldFilterOutAsset(InWorkspace, bOld);
					const bool bOtherFiltered = Processor->ShouldFilterOutAsset(OutOfWorkspace, bOld);
					ASSERT_THAT(IsFalse(bSystemFiltered, FString::Printf(TEXT("%s filtered out the focused System"), Case.Command)));
					ASSERT_THAT(IsTrue(bOtherFiltered != Case.bOtherSystemIncluded,
						FString::Printf(TEXT("%s: System outside the workspace %s"), Case.Command, bOtherFiltered ? TEXT("filtered out") : TEXT("included"))));
				}
			});
	}

	// CovID: G1-177 - Cross-asset transaction undo: Create Shared Variables (its transaction body) and Find/Replace Remove across
	// two assets each revert every touched asset with a single undo
	TEST_METHOD(CrossAssetTransactions_SingleUndoRevertsAllAssets)
	{
		TestCommandBuilder
			.Do(TEXT("Create Shared Variables transaction then undo"), [this]()
			{
				UUAFSystem* System = CreateSystem(TEXT("SYS_CovUndo"));
				ASSERT_THAT(IsNotNull(System));
				System->SetFlags(RF_Transactional);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("CovMoveMe"), TEXT("4.0"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<bool>(), TEXT("CovStay"), TEXT("true"))));
				UUAFSharedVariables* NewShared = CreateSharedVariables(TEXT("SV_CovUndoNew"));
				NewShared->SetFlags(RF_Transactional);

				// Same steps as FVariablesOutlinerMode::CreateSharedVariablesAssets after its (modal) save dialog
				{
					FScopedTransaction Transaction(NSLOCTEXT("UAFCovEditorTests", "CreateShared", "Creating new Shared Variables Asset"));
					UAnimNextVariableEntry* Entry = Cast<UAnimNextVariableEntry>(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovMoveMe")));
					ASSERT_THAT(IsNotNull(Entry));
					Cast<IUAFRigVMVariableInterface>(Entry)->SetVariableScope(EUAFVariableScope::Internal);
					ASSERT_THAT(IsNotNull(UE::UAF::UncookedOnly::FUtils::MoveVariableToAsset(Entry, NewShared)));
					ASSERT_THAT(IsNotNull(UE::UAF::UncookedOnly::FUtils::GetEditorData(System)->AddSharedVariables(NewShared)));
				}
				ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovMoveMe")), TEXT("Variable should have moved out of the System")));
				ASSERT_THAT(IsNotNull(UUAFRigVMAssetLibrary::FindEntry(NewShared, TEXT("CovMoveMe")), TEXT("Variable should be in the new SV")));

				ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
				ASSERT_THAT(IsNotNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovMoveMe")), TEXT("Undo should restore the variable in the System")));
				ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::FindEntry(NewShared, TEXT("CovMoveMe")), TEXT("Undo should remove the variable from the new SV")));
				bool bHasSharedEntry = false;
				for (const UUAFRigVMAssetEntry* Entry : UUAFTestBlueprintLibrary::GetEntries(System))
				{
					bHasSharedEntry |= Entry->IsA<UUAFSharedVariablesEntry>();
				}
				ASSERT_THAT(IsFalse(bHasSharedEntry, TEXT("Undo should remove the SV import from the System")));
				ASSERT_THAT(IsNotNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovStay"))));
			})
			.Then(TEXT("Find/Replace Remove across two Systems in one transaction then undo"), [this]()
			{
				UUAFSharedVariables* Shared = CreateSharedVariables(TEXT("SV_CovUndoReplace"));
				UUAFSystem* SystemA = CreateSystem(TEXT("SYS_CovUndoA"));
				UUAFSystem* SystemB = CreateSystem(TEXT("SYS_CovUndoB"));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared, FAnimNextParamType::GetType<float>(), TEXT("CovReplaced"), TEXT("1.0"))));
				TArray<UEdGraphPin*> FromPins;
				for (UUAFSystem* Host : { SystemA, SystemB })
				{
					Host->SetFlags(RF_Transactional);
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Host, Shared)));
					ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(Host), Shared, TEXT("CovReplaced"), FAnimNextParamType::GetType<float>(),
						FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 0.0f))));
					ASSERT_THAT(IsTrue(CountVariableNodes(Host, TEXT("CovReplaced")) == 1));
				}

				// SAnimAssetFindReplace::RemoveInAssets wraps every asset in one transaction; the processor removes the
				// nodes through FUtils::ReplaceVariableReferences(..., None)
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("CovReplaced"), FSoftObjectPath(Shared));
				{
					FScopedTransaction Transaction(NSLOCTEXT("UAFCovEditorTests", "Remove", "Remove Variable."));
					for (UUAFSystem* Host : { SystemA, SystemB })
					{
						UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(UE::UAF::UncookedOnly::FUtils::GetEditorData(Host), Find, FAnimNextSoftVariableReference());
					}
				}
				ASSERT_THAT(IsTrue(CountVariableNodes(SystemA, TEXT("CovReplaced")) == 0 && CountVariableNodes(SystemB, TEXT("CovReplaced")) == 0, TEXT("Remove should delete the nodes in both Systems")));
				ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
				ASSERT_THAT(IsTrue(CountVariableNodes(SystemA, TEXT("CovReplaced")) == 1, TEXT("One undo should restore the node in System A")));
				ASSERT_THAT(IsTrue(CountVariableNodes(SystemB, TEXT("CovReplaced")) == 1, TEXT("The same undo should restore the node in System B")));
			});
	}
	// CovID: G1-178 - Undo history stays valid across compiles: edit, compile, edit, compile, then undo twice restores each step and still compiles
	TEST_METHOD(UndoAcrossCompile_RestoresEachStepAndRecompiles)
	{
		UUAFSystem* System = CreateSystem(TEXT("SYS_CovUndoCompile"));
		ASSERT_THAT(IsNotNull(System));
		System->SetFlags(RF_Transactional);
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovEditorTests", "AddA", "Add A"));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("CovStepA"), TEXT("1.0"))));
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Compile after step A")));
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovEditorTests", "AddB", "Add B"));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<int32>(), TEXT("CovStepB"), TEXT("2"))));
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Compile after step B")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovStepB")), TEXT("First undo should remove step B")));
		ASSERT_THAT(IsNotNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovStepA")), TEXT("First undo must keep step A")));
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Compile after first undo")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovStepA")), TEXT("Second undo should remove step A")));
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Compile after second undo")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsNotNull(UUAFRigVMAssetLibrary::FindEntry(System, TEXT("CovStepA")), TEXT("Redo should restore step A")));
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Compile after redo")));
	}

	// Copies the variable getter nodes of InSource (names starting with InPrefix) and pastes them into InTarget the way the
	// workspace graph paste does (Controller ExportNodesToText -> UE::RigVM::Editor::Tools::PasteNodes). Returns pasted node count, -1 on failure.
	static int32 CopyVariableNodes(UUAFSystem* InSource, UUAFSystem* InTarget, TFunctionRef<bool(const URigVMVariableNode*)> InFilter)
	{
		IRigVMClientHost* SourceHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InSource));
		URigVMController* SourceController = SourceHost->GetControllerByName(TEXT("RigVMGraph"));
		TArray<FName> NodeNames;
		for (URigVMNode* Node : SourceController->GetGraph()->GetNodes())
		{
			if (const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node))
			{
				if (InFilter(VariableNode))
				{
					NodeNames.Add(Node->GetFName());
				}
			}
		}
		if (NodeNames.IsEmpty())
		{
			return -1;
		}
		const FString Clipboard = SourceController->ExportNodesToText(NodeNames);
		IRigVMClientHost* TargetHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InTarget));
		URigVMController* TargetController = TargetHost->GetControllerByName(TEXT("RigVMGraph"));
		const int32 NodesBefore = TargetController->GetGraph()->GetNodes().Num();
		if (!UE::RigVM::Editor::Tools::PasteNodes(FVector2D(400.0, 0.0), Clipboard, TargetController, TargetController->GetGraph(),
			TargetHost->GetLocalFunctionLibrary(), TargetHost->GetRigVMGraphFunctionHost().GetInterface(), true, false))
		{
			return -1;
		}
		return TargetController->GetGraph()->GetNodes().Num() - NodesBefore;
	}

	// Source System reading a shared variable (CovPasted) and a local variable (CovLocal). Returns nullptr (failure reported) if any step fails.
	UUAFSystem* MakePasteSource(UUAFSharedVariables*& OutShared)
	{
		OutShared = CreateSharedVariables(TEXT("SV_CovPaste"));
		UUAFSystem* Source = CreateSystem(TEXT("SYS_CovPasteSource"));
		if (!Assert.IsNotNull(OutShared, TEXT("Paste source: could not create the Shared Variables asset"))
			|| !Assert.IsNotNull(Source, TEXT("Paste source: could not create the System"))
			|| !Assert.IsNotNull(UAFTestsUtilities::AddVariable(OutShared, FAnimNextParamType::GetType<float>(), TEXT("CovPasted"), TEXT("1.0")), TEXT("Paste source: could not add CovPasted"))
			|| !Assert.IsNotNull(UAFTestsUtilities::AddVariable(Source, FAnimNextParamType::GetType<float>(), TEXT("CovLocal"), TEXT("2.0")), TEXT("Paste source: could not add CovLocal"))
			|| !Assert.IsNotNull(UAFTestsUtilities::AddSharedVariables(Source, OutShared), TEXT("Paste source: could not import the Shared Variables")))
		{
			return nullptr;
		}
		TArray<UEdGraphPin*> FromPins;
		if (!Assert.IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(Source), OutShared, TEXT("CovPasted"), FAnimNextParamType::GetType<float>(),
				FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 0.0f)), TEXT("Paste source: could not add the CovPasted node"))
			|| !Assert.IsNotNull(UAFTestsUtilities::AddVariableNode(GetMainEdGraph(Source), Source, TEXT("CovLocal"), FAnimNextParamType::GetType<float>(),
				FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(200.0f, 150.0f)), TEXT("Paste source: could not add the CovLocal node"))
			|| !Assert.IsTrue(CountVariableNodes(Source, TEXT("CovPasted")) == 1 && CountVariableNodes(Source, TEXT("CovLocal")) == 1, TEXT("Paste source: expected one CovPasted and one CovLocal node")))
		{
			return nullptr;
		}
		return Source;
	}

	// CovID: G1-179 - Copy/paste across assets: variable nodes paste into another System that has the same variables
	// (shared import + local variable of the same name/type), keep their variable bindings and the target compiles
	TEST_METHOD(CopyPaste_NodesWithVariableRefsIntoSystemWithSameVariables)
	{
		UUAFSharedVariables* Shared = nullptr;
		UUAFSystem* Source = MakePasteSource(Shared);
		ASSERT_THAT(IsNotNull(Source));
		UUAFSystem* Target = CreateSystem(TEXT("SYS_CovPasteTarget"));
		ASSERT_THAT(IsNotNull(Target));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Target, FAnimNextParamType::GetType<float>(), TEXT("CovLocal"), TEXT("5.0"))));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Target, Shared)));

		const int32 Pasted = CopyVariableNodes(Source, Target, [](const URigVMVariableNode*) { return true; });
		ASSERT_THAT(IsTrue(Pasted == 2, FString::Printf(TEXT("Pasted %d nodes, expected 2"), Pasted)));
		ASSERT_THAT(IsTrue(CountVariableNodes(Target, TEXT("CovPasted")) == 1, TEXT("Shared variable node not pasted with its binding")));
		ASSERT_THAT(IsTrue(CountVariableNodes(Target, TEXT("CovLocal")) == 1, TEXT("Local variable node not pasted with its binding")));
		UUAFRigVMAssetLibrary::RecompileVM(Target);
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetCompilationState(Target) == EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("Target should compile after the paste")));
	}

#if UAF_COVERAGE_KNOWN_BUGS
	// CovID: G1-179 - KNOWN BUG: pasting variable nodes into a System that lacks the variables (no local variable, no SV import)
	// fails the whole paste. Symptom: RigVMController logs "Unexpected failure during ImportNodesFromText"
	// (RigVMController.cpp:4718) and nothing is pasted; the user gets no "missing variable" message and no variable/import is created.
	// Repro: copy a Get <SharedVar> node from a System importing SV_X, paste into a fresh System.
	// Expected (plan G1-179): nodes pasted; missing references created or flagged.
	TEST_METHOD(CopyPaste_NodesWithMissingVariableRefs_KnownBug)
	{
		UUAFSharedVariables* Shared = nullptr;
		UUAFSystem* Source = MakePasteSource(Shared);
		ASSERT_THAT(IsNotNull(Source));
		UUAFSystem* Target = CreateSystem(TEXT("SYS_CovPasteMissing"));
		ASSERT_THAT(IsNotNull(Target));
		const int32 Pasted = CopyVariableNodes(Source, Target, [](const URigVMVariableNode*) { return true; });
		ASSERT_THAT(IsTrue(Pasted == 2, FString::Printf(TEXT("Pasted %d nodes into a System without the variables, expected 2"), Pasted)));
		const bool bLocalCreated = UUAFRigVMAssetLibrary::FindEntry(Target, TEXT("CovLocal")) != nullptr;
		const bool bSharedImported = UUAFTestBlueprintLibrary::GetSharedVariablesEntryPaths(Target).Contains(Shared->GetPathName());
		UUAFRigVMAssetLibrary::RecompileVM(Target);
		ASSERT_THAT(IsTrue((bLocalCreated && bSharedImported) || UUAFRigVMAssetLibrary::GetCompilationState(Target) != EAnimNextRigVMAssetState::CompiledWithSuccess,
			TEXT("Missing variable references were neither created nor flagged")));
	}
#endif

#if UAF_COVERAGE_KNOWN_BUGS
	// CovID: G1-179 - Pins down today's behaviour for the known bug above: pasting into a System without the variables is
	// rejected with an error and leaves the target unchanged (no partial paste, no crash)
	// KNOWN BUG: the rejected paste leaves an undo action open on the target graph. UE::RigVM::Editor::Tools::ImportNodesFromText
	// (RigVMEditorTools.cpp) opens its "Import Nodes." bracket but only closes or cancels it when nodes were imported, so the
	// action stack ensures (CurrentActions.IsEmpty()) when it is destroyed. Expected: the bracket is cancelled on failure.
	TEST_METHOD(CopyPaste_NodesWithMissingVariableRefs_RejectedCleanly)
	{
		UUAFSharedVariables* Shared = nullptr;
		UUAFSystem* Source = MakePasteSource(Shared);
		ASSERT_THAT(IsNotNull(Source));
		UUAFSystem* Target = CreateSystem(TEXT("SYS_CovPasteMissing"));
		ASSERT_THAT(IsNotNull(Target));
		IRigVMClientHost* TargetHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(Target));
		ASSERT_THAT(IsNotNull(TargetHost));
		URigVMController* TargetController = TargetHost->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(TargetController));
		const int32 NodesBefore = TargetController->GetGraph()->GetNodes().Num();
		// Required: the rejection must be reported (0 = at least once)
		TestRunner->AddExpectedError(TEXT("Unexpected failure during ImportNodesFromText"), EAutomationExpectedErrorFlags::Contains, 0);
		const int32 Pasted = CopyVariableNodes(Source, Target, [](const URigVMVariableNode*) { return true; });
		const int32 NodesAfter = TargetController->GetGraph()->GetNodes().Num();
		UE_LOGF(LogUAFCoverage, Display, "[UAFCov] Paste into System without the variables: result %d, nodes %d -> %d", Pasted, NodesBefore, NodesAfter);
		ASSERT_THAT(IsTrue(Pasted == -1, FString::Printf(TEXT("Paste into a System without the variables should be rejected, but it pasted %d nodes"), Pasted)));
		ASSERT_THAT(IsTrue(NodesAfter == NodesBefore, FString::Printf(TEXT("A rejected paste must leave the target graph unchanged (nodes %d -> %d)"), NodesBefore, NodesAfter)));
	}
#endif

	// CovID: G1-184 - A System whose imported Shared Variables asset was deleted still opens in the workspace editor, focuses
	// its document and lists the root in the outliner (no crash)
	TEST_METHOD(WorkspaceWithDeletedAsset_OpensWithoutCrash)
	{
		TSharedRef<TWeakObjectPtr<UUAFSystem>> System = MakeShared<TWeakObjectPtr<UUAFSystem>>();
		TSharedRef<FSoftObjectPath> DeletedPath = MakeShared<FSoftObjectPath>();

		TestCommandBuilder
			.Do(TEXT("System importing a Shared Variables asset; force delete the SV"), [this, System, DeletedPath]()
			{
				*System = CreateSystem(TEXT("SYS_CovMissing"));
				UUAFSharedVariables* Shared = CreateSharedVariables(TEXT("SV_CovMissing"));
				ASSERT_THAT(IsNotNull(System->Get()));
				ASSERT_THAT(IsNotNull(Shared));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(Shared, FAnimNextParamType::GetType<float>(), TEXT("CovGone"), TEXT("1.0"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System->Get(), Shared)));
				*DeletedPath = FSoftObjectPath(Shared);
				// The dangling import is reported by the compiler (FUtils::CompileVariables) - that is the expected "reports" behaviour
				TestRunner->AddExpectedError(TEXT("Invalid shared variables entry found"), EAutomationExpectedErrorFlags::Contains, 0);
				TArray<UObject*> ToDelete = { Shared };
				ASSERT_THAT(IsTrue(ObjectTools::ForceDeleteObjects(ToDelete, false) == 1, TEXT("Force delete of the SV failed")));
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				ASSERT_THAT(IsNull(DeletedPath->ResolveObject(), TEXT("Deleted SV still resolves")));
				ASSERT_THAT(IsTrue(Open(System->Get()), TEXT("System with a deleted import did not open")));
			})
			.Until(TEXT("Workspace editor focused on the System"), [this, System]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				return Editor && DocumentBelongsTo(Editor->GetFocusedWorkspaceDocument().GetObject(), System->Get());
			}, FTimespan::FromSeconds(10))
			.Then(TEXT("Outliner lists the root; the deleted SV is not resolved"), [this, System, DeletedPath]()
			{
				UE::Workspace::IWorkspaceEditor* Editor = FindWorkspaceEditor(System->Get());
				ASSERT_THAT(IsNotNull(Editor));
				TArray<FAssetData> Assets;
				Editor->GetAssets(Assets, true);
				TArray<FString> Paths;
				for (const FAssetData& Data : Assets)
				{
					Paths.Add(Data.GetSoftObjectPath().ToString());
				}
				UE_LOGF(LogUAFCoverage, Display, "[UAFCov] Outliner assets with a deleted import: %ls", *FString::Join(Paths, TEXT(", ")));
				ASSERT_THAT(IsTrue(Paths.Contains(FSoftObjectPath(System->Get()).ToString()), FString::Printf(TEXT("Root System missing from the outliner: %s"), *FString::Join(Paths, TEXT(", ")))));
				ASSERT_THAT(IsTrue(UUAFTestBlueprintLibrary::GetSharedVariablesEntryPaths(System->Get()) == TArray<FString>{ TEXT("None") }, TEXT("Dangling import should read as None")));
			});
	}
};

} // namespace UE::UAF::Coverage::Editor

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
