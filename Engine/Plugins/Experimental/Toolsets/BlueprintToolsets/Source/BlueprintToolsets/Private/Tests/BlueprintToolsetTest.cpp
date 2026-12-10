// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintToolset.h"

#include "AssetToolsModule.h"
#include "Audio/ActorSoundParameterInterface.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintEditorLibrary/BlueprintGraphEditor.h"
#include "BlueprintEditorLibrary/BlueprintGraphPin.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "Components/ActorComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptActor.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Factories/BlueprintFactory.h"
#include "Factories/BlueprintFunctionLibraryFactory.h"
#include "Factories/BlueprintInterfaceFactory.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Interfaces/NetworkPredictionInterface.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "K2Node.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/ComponentEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LayeredGraphLayout.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Model.h"
#include "ObjectTools.h"
#include "Templates/UniquePtr.h"
#include "Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FBlueprintToolsetSpec, "AIAssistant.Toolsets.BlueprintToolsets.BlueprintToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Where Blueprint fixtures are created. Some fixtures deliberately fail to compile, so they must be
	// deleted when the spec ends: a later PIE session recompiles every loaded Blueprint and its errors
	// would be attributed to whichever test is running then.
	TUniquePtr<FTestAssetSandbox> Sandbox;

	// Creates a Blueprint asset fixture in the sandbox (mirrors FActorToolsetSpec::CreateTestBlueprint).
	UBlueprint* CreateTestBlueprint(const FString& NamePrefix, UClass* ParentClass)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const FString Name = FTestAssetSandbox::UniqueName(*FString::Printf(TEXT("BP_BlueprintToolsetTest_%s"), *NamePrefix));
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = ParentClass;
		return Cast<UBlueprint>(
			AssetTools.CreateAsset(Name, Sandbox->Folder(), UBlueprint::StaticClass(), Factory));
	}

	UBlueprint* CreateActorBlueprint(const FString& NamePrefix = TEXT("BP"))
	{
		return CreateTestBlueprint(NamePrefix, AActor::StaticClass());
	}

	// Placed actor fixtures live in the editor world and are destroyed by DestroyPlacedActors.
	AActor* PlaceActor(UClass* ActorClass)
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transactional;
		return World->SpawnActor<AActor>(ActorClass, FTransform::Identity, SpawnParams);
	}

	// Blueprint compiles reinstance placed actors, so the current instances are looked up by class.
	TArray<AActor*> PlacedActorsOf(UClass* ActorClass)
	{
		TArray<AActor*> Actors;
		for (TActorIterator<AActor> It(GEditor->GetEditorWorldContext().World(), ActorClass); It; ++It)
		{
			Actors.Add(*It);
		}
		return Actors;
	}

	// EditorDestroyActor also removes the actor from the editor selection, which a later undo would otherwise resolve.
	void DestroyPlacedActor(AActor* Actor)
	{
		GEditor->SelectNone(false, true, false);
		GEditor->GetEditorWorldContext().World()->EditorDestroyActor(Actor, true);
	}

	void DestroyPlacedActors(UClass* ActorClass)
	{
		for (AActor* Actor : PlacedActorsOf(ActorClass))
		{
			DestroyPlacedActor(Actor);
		}
	}

	// A Blueprint made from a placed StaticMeshActor tagged FromLevel, with two placed instances.
	UBlueprint* CreateBlueprintWithPlacedInstances(const FString& MountPoint, const FString& AssetName)
	{
		AActor* Source = PlaceActor(AStaticMeshActor::StaticClass());
		Source->Tags.Add(TEXT("FromLevel"));
		UBlueprint* Blueprint = UBlueprintToolset::CreateFromActor(MountPoint, AssetName, Source, false);
		DestroyPlacedActor(Source);
		if (Blueprint)
		{
			PlaceActor(Blueprint->GeneratedClass);
			PlaceActor(Blueprint->GeneratedClass);
		}
		return Blueprint;
	}

	// Bound events resolve the component through its SCS template and the skeleton's variable, hence the compile.
	USphereComponent* AddSphereComponent(UBlueprint* Blueprint)
	{
		USCS_Node* Node = Blueprint->SimpleConstructionScript->CreateNode(USphereComponent::StaticClass(), TEXT("TestSphere"));
		Blueprint->SimpleConstructionScript->AddNode(Node);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		return Cast<USphereComponent>(Node->ComponentTemplate);
	}

	UBlueprint* CreateInterfaceBlueprint(const FString& NamePrefix)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const FString Name = FTestAssetSandbox::UniqueName(*FString::Printf(TEXT("BPI_BlueprintToolsetTest_%s"), *NamePrefix));
		UBlueprint* Blueprint = Cast<UBlueprint>(AssetTools.CreateAsset(
			Name, Sandbox->Folder(), UBlueprint::StaticClass(), NewObject<UBlueprintInterfaceFactory>()));
		UBlueprintToolset::CompileBlueprint(Blueprint, false);
		return Blueprint;
	}

	// Creates a Blueprint of a type the asset factories for actor Blueprints do not make, such as a function or macro library.
	UBlueprint* CreateTypedBlueprint(const FString& NamePrefix, UClass* ParentClass, EBlueprintType Type)
	{
		const FString Name = FTestAssetSandbox::UniqueName(*FString::Printf(TEXT("BP_BlueprintToolsetTest_%s"), *NamePrefix));
		UPackage* Package = CreatePackage(*(Sandbox->Folder() / Name));
		return FKismetEditorUtilities::CreateBlueprint(ParentClass, Package, FName(*Name), Type,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	}

	// Adds a member variable spelled TypeName and returns the type it was created with, or unset if none was.
	TOptional<FEdGraphPinType> AddedVariableType(UBlueprint* Blueprint, const FString& Name, const FString& TypeName,
		const FBlueprintAddVariableOptions& Options = FBlueprintAddVariableOptions())
	{
		const FString Error = CaptureError([Blueprint, &Name, &TypeName, &Options]() { UBlueprintToolset::AddVariable(Blueprint, Name, TypeName, Options); });
		TestEqual(FString::Printf(TEXT("%s: no error"), *TypeName), Error, FString());
		return UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, Name);
	}

	void ExpectTerminalType(const FString& What, const TOptional<FEdGraphPinType>& Type, FName Category, const UObject* Object)
	{
		if (!TestTrue(FString::Printf(TEXT("%s: variable exists"), *What), Type.IsSet()))
		{
			return;
		}
		TestEqual(FString::Printf(TEXT("%s: category"), *What), Type->PinCategory, Category);
		TestEqual(FString::Printf(TEXT("%s: type object"), *What), static_cast<const UObject*>(Type->PinSubCategoryObject.Get()), Object);
		TestEqual(FString::Printf(TEXT("%s: container"), *What), Type->ContainerType, EPinContainerType::None);
	}

	UEdGraph* EventGraph(UBlueprint* Blueprint)
	{
		return UBlueprintToolset::GetGraph(Blueprint, TEXT("EventGraph"));
	}

	// Returns the first reference whose palette entry is MenuText, or empty if none.
	FString ReferenceForPaletteEntry(UEdGraph* Graph, const FString& MenuText)
	{
		const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, MenuText);
		return Matches.IsEmpty() ? FString() : Matches[0].Reference;
	}

	// Returns a named pin from NodeInfo's input or output pins, or an empty PinInfo if absent.
	FBlueprintPinInfo FindPin(const FBlueprintNodeInfo& NodeInfo, const FString& Name, bool bInput)
	{
		const TArray<FBlueprintPinInfo>& Pins = bInput ? NodeInfo.InputPins : NodeInfo.OutputPins;
		for (const FBlueprintPinInfo& Pin : Pins)
		{
			if (Pin.Name == Name)
			{
				return Pin;
			}
		}
		return FBlueprintPinInfo();
	}

	FBlueprintNodeInfo NodeInfo(UEdGraphNode* Node)
	{
		return UBlueprintToolset::GetNodeInfos({Node})[0];
	}

	// Places the node a reference names at Pos, for fixtures; the toolset has no node-creation tool.
	UEdGraphNode* PlaceNode(UEdGraph* Graph, const FString& Reference, const FIntPoint& Pos)
	{
		UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D(Pos.X, Pos.Y));
		if (Node)
		{
			UBlueprintEditorLibrary::SetNodePos(Node, Pos);
		}
		return Node;
	}

	// Wires OutputPin to InputPin, for fixtures; graphs are edited through the DSL, not the toolset.
	void Connect(const FBlueprintPinID& OutputPin, const FBlueprintPinID& InputPin)
	{
		TestTrue(TEXT("Fixture pins connect"), UBlueprintGraphPinLibrary::TryCreateConnection(
			UBlueprintToolset::ResolvePin(OutputPin), UBlueprintToolset::ResolvePin(InputPin)));
	}

	// Sets an input pin's default value, for fixtures.
	void SetValue(const FBlueprintPinID& Pin, const FString& Value)
	{
		TestTrue(TEXT("Fixture pin value set"), UBlueprintGraphPinLibrary::SetPinValue(UBlueprintToolset::ResolvePin(Pin), Value));
	}

	// Adds a standalone comment box covering Rect, for fixtures.
	UEdGraphNode_Comment* AddBox(UEdGraph* Graph, const FString& Text, const FBox2D& Rect)
	{
		UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
		return Editor ? Editor->AddCommentNode(Text, Rect.Min, Rect.GetSize()) : nullptr;
	}

	// Wraps Nodes in a comment box, for fixtures.
	UEdGraphNode_Comment* WrapInBox(UEdGraph* Graph, const FString& Text, const TArray<UEdGraphNode*>& Nodes)
	{
		TArray<UK2Node*> K2Nodes;
		for (UEdGraphNode* Node : Nodes)
		{
			if (UK2Node* K2Node = Cast<UK2Node>(Node))
			{
				K2Nodes.Add(K2Node);
			}
		}
		UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
		return Editor ? Editor->AddCommentToNodes(Text, K2Nodes) : nullptr;
	}

	// Wires a Create Event node's OutputDelegate to CallSearch's DelegatePinName input; returns
	// the Create Event node.
	UK2Node_CreateDelegate* CreateEventBoundToCall(
		UEdGraph* Graph, const FString& CallSearch, const FString& DelegatePinName)
	{
		const FString CallReference = ReferenceForPaletteEntry(Graph, CallSearch);
		UEdGraphNode* CreateEventNode = PlaceNode(
			Graph, TEXT("|CreateDelegate"), FIntPoint::ZeroValue);
		UEdGraphNode* CallNode = PlaceNode(Graph, CallReference, FIntPoint(400, 0));
		const FBlueprintPinInfo OutputDelegatePin = FindPin(NodeInfo(CreateEventNode), TEXT("OutputDelegate"), false);
		const FBlueprintPinInfo DelegateInputPin = FindPin(NodeInfo(CallNode), DelegatePinName, true);
		Connect(OutputDelegatePin.PinId, DelegateInputPin.PinId);
		return Cast<UK2Node_CreateDelegate>(CreateEventNode);
	}

	// One mutating tool call and the state it changes, for the undo check.
	struct FUndoScenario
	{
		// Calls the tool once.
		TFunction<void()> Act;
		// True once the tool's change is in place; false again after it is undone.
		TFunction<bool()> HasChange;
	};

	bool HasGraph(UBlueprint* Blueprint, const FString& Name)
	{
		return UBlueprintToolset::ListGraphs(Blueprint).ContainsByPredicate([&Name](const UEdGraph* Graph) { return Graph && Graph->GetName() == Name; });
	}

	bool HasVariable(UBlueprint* Blueprint, const FString& Name)
	{
		return FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, FName(*Name)) != INDEX_NONE;
	}

	// The change to undo is checked against the node count of one graph.
	FUndoScenario NodeCountScenario(UEdGraph* Graph, TFunction<void()> Act)
	{
		const int32 Before = Graph->Nodes.Num();
		return { MoveTemp(Act), [Graph, Before]() { return Graph->Nodes.Num() != Before; } };
	}

	// Places a node the way the editor does, after Setup has pointed it at its member.
	template <typename NodeType>
	NodeType* SpawnNode(UEdGraph* Graph, TFunctionRef<void(NodeType*)> Setup)
	{
		FGraphNodeCreator<NodeType> Creator(*Graph);
		NodeType* Node = Creator.CreateNode();
		Setup(Node);
		Creator.Finalize();
		return Node;
	}

	const UEdGraphPin* NativePin(UEdGraphNode* Node, const FString& Name)
	{
		return Node ? Node->FindPin(FName(*Name)) : nullptr;
	}

END_DEFINE_SPEC(FBlueprintToolsetSpec)

void FBlueprintToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("BlueprintToolsetSpecTemp"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// -------------------------------------------------------------------------
	// Creation / compilation / graph listing
	// -------------------------------------------------------------------------

	Describe(TEXT("Create"), [this]()
	{
		It(TEXT("creates a Blueprint asset with the given parent class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			if (TestNotNull(TEXT("Created"), Blueprint))
			{
				check(Blueprint);
				TestNotNull(TEXT("Generated class is an Actor subclass"), Blueprint->GeneratedClass.Get());
				TestTrue(TEXT("CDO is an Actor"), Blueprint->GeneratedClass->GetDefaultObject()->IsA<AActor>());
			}
		});

		It(TEXT("raises for a non-UObject asset type"), [this]()
		{
			const FString Error = CaptureError([&]() { UBlueprintToolset::Create(TEXT("/Engine/Transient"), TEXT("BadType"), nullptr); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("creates via the real Create() entry point at a validated path, and raises on a duplicate name"), [this]()
		{
			// UBlueprintToolset::Create validates its path (UToolsetLibrary::ValidateAssetPath
			// rejects /Engine/Transient), so this needs a real mounted root, unlike the other
			// Create-block fixtures which go straight through IAssetTools.
			const FString MountPoint = TEXT("/BlueprintToolsetCreateTest/");
			const FString MountDir = FPaths::AutomationTransientDir() / TEXT("BlueprintToolsetCreateTest");
			IFileManager::Get().MakeDirectory(*MountDir, true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);

			UBlueprint* Blueprint = UBlueprintToolset::Create(MountPoint, TEXT("MyBlueprint"), AActor::StaticClass());
			TestNotNull(TEXT("Created via Create()"), Blueprint);

			const FString Error = CaptureError([&]() { UBlueprintToolset::Create(MountPoint, TEXT("MyBlueprint"), AActor::StaticClass()); });
			TestTrue(TEXT("Duplicate raises"), Error.Contains(TEXT("already exists")));

			if (Blueprint) { ObjectTools::ForceDeleteObjects({Blueprint}, false); }
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		});

		It(TEXT("creates function library, component and interface Blueprints, and names AddInterface for an interface class"), [this]()
		{
			const FString MountPoint = TEXT("/BlueprintToolsetCreateKindsTest/");
			const FString MountDir = FPaths::AutomationTransientDir() / TEXT("BlueprintToolsetCreateKindsTest");
			IFileManager::Get().MakeDirectory(*MountDir, true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);
			TArray<UObject*> Created;

			UBlueprint* Library = UBlueprintToolset::Create(MountPoint, TEXT("MyLibrary"), UBlueprintFunctionLibrary::StaticClass());
			Created.Add(Library);
			TestTrue(TEXT("Function library"), Library && Library->BlueprintType == BPTYPE_FunctionLibrary);

			UBlueprint* Component = UBlueprintToolset::Create(MountPoint, TEXT("MyComponent"), USceneComponent::StaticClass());
			Created.Add(Component);
			TestTrue(TEXT("Component Blueprint"), Component && Component->GeneratedClass && Component->GeneratedClass->IsChildOf(USceneComponent::StaticClass()));

			UBlueprint* Interface = nullptr;
			FString Error = CaptureError([&Interface, &MountPoint]() { Interface = UBlueprintToolset::Create(MountPoint, TEXT("MyInterface"), UInterface::StaticClass()); });
			Created.Add(Interface);
			TestEqual(TEXT("Interface: no error"), Error, FString());
			TestTrue(TEXT("Blueprint Interface"), Interface && Interface->BlueprintType == BPTYPE_Interface);

			Error = CaptureError([&Created, &MountPoint]() { Created.Add(UBlueprintToolset::Create(MountPoint, TEXT("NotAnInterface"), UNetworkPredictionInterface::StaticClass())); });
			TestTrue(TEXT("An interface class names AddInterface"), Error.Contains(TEXT("AddInterface")));

			Created.Remove(nullptr);
			ObjectTools::ForceDeleteObjects(Created, false);
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		});

		It(TEXT("CreateMacroLibrary creates a Macro Library for a parent class, and raises for a missing or interface parent"), [this]()
		{
			const FString MountPoint = TEXT("/BlueprintToolsetCreateMacrosTest/");
			const FString MountDir = FPaths::AutomationTransientDir() / TEXT("BlueprintToolsetCreateMacrosTest");
			IFileManager::Get().MakeDirectory(*MountDir, true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);

			UBlueprint* Macros = UBlueprintToolset::CreateMacroLibrary(MountPoint, TEXT("MyMacros"), AActor::StaticClass());
			TestTrue(TEXT("Macro Library"), Macros && Macros->BlueprintType == BPTYPE_MacroLibrary);
			TestTrue(TEXT("For Actors"), Macros && Macros->ParentClass == AActor::StaticClass());

			FString Error = CaptureError([&MountPoint]() { UBlueprintToolset::CreateMacroLibrary(MountPoint, TEXT("NoParent"), nullptr); });
			TestTrue(TEXT("Null parent raises"), Error.Contains(TEXT("ParentClass")));
			Error = CaptureError([&MountPoint]() { UBlueprintToolset::CreateMacroLibrary(MountPoint, TEXT("InterfaceParent"), UNetworkPredictionInterface::StaticClass()); });
			TestTrue(TEXT("Interface parent raises"), Error.Contains(TEXT("NetworkPredictionInterface")));
			Error = CaptureError([&MountPoint]() { UBlueprintToolset::CreateMacroLibrary(MountPoint, TEXT("MyMacros"), AActor::StaticClass()); });
			TestTrue(TEXT("Duplicate raises"), Error.Contains(TEXT("already exists")));

			if (Macros) { ObjectTools::ForceDeleteObjects({Macros}, false); }
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		});
	});

	Describe(TEXT("CompileBlueprint"), [this]()
	{
		It(TEXT("compiles a dirty Blueprint to up-to-date"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* PrintNode = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
			UEdGraphNode* TickEvent = UBlueprintToolset::FindNodes(Graph)[2];
			Connect(
				FindPin(NodeInfo(TickEvent), TEXT("then"), false).PinId,
				FindPin(NodeInfo(PrintNode), TEXT("execute"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Up to date"), (int32)Blueprint->Status, (int32)BS_UpToDate);
		});

		It(TEXT("raises with compile errors on failure"), [this]()
		{
			// The checks read the compiler's English message text.
			BlueprintDslTest::FScopedEnglishMessages English;
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			// A graph with an unconnected required pin (Cast node with no target) reliably fails.
			UEdGraphNode* Cast = PlaceNode(Graph, TEXT("cast Actor"), FIntPoint::ZeroValue);
			UEdGraphNode* TickEvent = UBlueprintToolset::FindNodes(Graph)[2];
			Connect(
				FindPin(NodeInfo(TickEvent), TEXT("then"), false).PinId,
				FindPin(NodeInfo(Cast), TEXT("execute"), true).PinId);
			// The compile is expected to genuinely fail (that is what this test exercises), so
			// the compiler's own error logging must be pre-registered - an unregistered Error-
			// severity log line fails the Automation test regardless of the assertions below.
			AddExpectedErrorPlain(TEXT("is undetermined"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("is invalid"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString Error = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Compile Errors")));
			// The message body must be the node's real compiler diagnostic (UEdGraphNode::ErrorMsg,
			// which is what the compiler's own error log lines above are built from), not the
			// node-comment-bubble text (UBlueprintEditorLibrary::GetNodeComment), which is empty
			// here since this node has no user-authored comment.
			TestTrue(TEXT("Includes the real compiler diagnostic, not empty comment text"),
				Error.Contains(TEXT("is undetermined")) || Error.Contains(TEXT("is invalid")));
		});
	});

	Describe(TEXT("Compile"), [this]()
	{
		It(TEXT("ReportsNonNodeErrorsAndWarnings"), [this]()
		{
			// The checked messages are the compiler's English text.
			BlueprintDslTest::FScopedEnglishMessages English;
			// A member variable fails a function library's compile with an error attached to the Blueprint, not to a node.
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
			UBlueprint* Broken = Cast<UBlueprint>(AssetTools.CreateAsset(FTestAssetSandbox::UniqueName(TEXT("BPFL_BlueprintToolsetTest_NonNodeError")),
				Sandbox->Folder(), UBlueprint::StaticClass(), NewObject<UBlueprintFunctionLibraryFactory>()));
			if (!TestNotNull(TEXT("the function library"), Broken))
			{
				return;
			}
			check(Broken);
			AddExpectedErrorPlain(TEXT("cannot be declared in FunctionLibrary"), EAutomationExpectedErrorFlags::Contains, -1);
			FBlueprintEditorUtils::AddMemberVariable(Broken, TEXT("Unwanted"), FEdGraphPinType(UEdGraphSchema_K2::PC_Boolean, NAME_None, nullptr, EPinContainerType::None, false, FEdGraphTerminalType()));
			const FString Error = CaptureError([Broken]() { UBlueprintToolset::CompileBlueprint(Broken, false); });
			TestTrue(FString::Printf(TEXT("the error names the variable's problem (got: %s)"), *Error),
				Error.Contains(TEXT("Unwanted")) && Error.Contains(TEXT("cannot be declared in FunctionLibrary")));
			int32 Occurrences = 0;
			for (int32 Index = Error.Find(TEXT("cannot be declared in FunctionLibrary")); Index != INDEX_NONE;
				Index = Error.Find(TEXT("cannot be declared in FunctionLibrary"), ESearchCase::IgnoreCase, ESearchDir::FromStart, Index + 1))
			{
				++Occurrences;
			}
			TestEqual(FString::Printf(TEXT("the error is listed once (got: %s)"), *Error), Occurrences, 1);

			// Expose on Spawn without Instance Editable warns about the variable, not about a node.
			UBlueprint* Warned = CreateActorBlueprint(TEXT("NonNodeWarning"));
			AddExpectedMessagePlain(TEXT("Expose on Spawn"), EAutomationExpectedMessageFlags::Contains, -1);
			FBlueprintEditorUtils::AddMemberVariable(Warned, TEXT("Spawned"), FEdGraphPinType(UEdGraphSchema_K2::PC_Real, UEdGraphSchema_K2::PC_Float, nullptr, EPinContainerType::None, false, FEdGraphTerminalType()));
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Warned, TEXT("Spawned"), nullptr, FBlueprintMetadata::MD_ExposeOnSpawn, TEXT("true"));
			TArray<FString> Messages;
			const FString WarningError = CaptureError([&Messages, Warned]() { Messages = UBlueprintToolset::CompileBlueprint(Warned, false); });
			TestTrue(FString::Printf(TEXT("warnings alone do not raise (got: %s)"), *WarningError), WarningError.IsEmpty());
			const FString Joined = FString::Join(Messages, TEXT("\n"));
			TestEqual(FString::Printf(TEXT("the warning is returned once (got: %s)"), *Joined),
				Messages.FilterByPredicate([](const FString& Message) { return Message.Contains(TEXT("Expose on Spawn")); }).Num(), 1);
			TestTrue(FString::Printf(TEXT("the warning is marked as one (got: %s)"), *Joined),
				Messages.ContainsByPredicate([](const FString& Message) { return Message.StartsWith(TEXT("Warning: ")) && Message.Contains(TEXT("Spawned")); }));

			const FString AsError = CaptureError([Warned]() { UBlueprintToolset::CompileBlueprint(Warned, true); });
			TestTrue(FString::Printf(TEXT("warnings as errors raises with the warning (got: %s)"), *AsError),
				AsError.Contains(TEXT("Expose on Spawn")) && AsError.Contains(TEXT("Spawned")));
		});

		It(TEXT("KeepsPlacedActorsWhenItsTransactionIsUndone"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("PlacedUndo"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!TestNotNull(TEXT("the editor world"), World) || !TestNotNull(TEXT("the generated class"), Blueprint->GeneratedClass.Get()))
			{
				return;
			}
			check(World && GEditor);
			const auto Placed = [World, Blueprint]()
			{
				TArray<AActor*> Actors;
				for (AActor* Actor : World->PersistentLevel ? World->PersistentLevel->Actors : TArray<TObjectPtr<AActor>>())
				{
					if (IsValid(Actor) && Actor->IsA(Blueprint->GeneratedClass))
					{
						Actors.Add(Actor);
					}
				}
				return Actors;
			};
			for (int32 Index = 0; Index < 3; ++Index)
			{
				World->SpawnActor<AActor>(Blueprint->GeneratedClass);
			}
			if (!TestEqual(TEXT("three placed"), Placed().Num(), 3))
			{
				return;
			}
			// As a script does: change the Blueprint and compile it inside one transaction, then undo that.
			GEditor->BeginTransaction(INVTEXT("Compile inside a transaction"));
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Added"), FEdGraphPinType(UEdGraphSchema_K2::PC_Boolean, NAME_None, nullptr, EPinContainerType::None, false, FEdGraphTerminalType()));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			GEditor->EndTransaction();
			GEditor->UndoTransaction();
			TestEqual(TEXT("still three placed after undo"), Placed().Num(), 3);
			for (AActor* Actor : Placed())
			{
				World->DestroyActor(Actor);
			}
		});

		It(TEXT("ReturnsNothingForACleanCompile"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("CleanCompile"));
			TArray<FString> Messages;
			const FString Error = CaptureError([&Messages, Blueprint]() { Messages = UBlueprintToolset::CompileBlueprint(Blueprint, true); });
			TestTrue(FString::Printf(TEXT("no error (got: %s)"), *Error), Error.IsEmpty());
			TestEqual(FString::Printf(TEXT("no messages (got: %s)"), *FString::Join(Messages, TEXT("\n"))), Messages.Num(), 0);
		});

		It(TEXT("KeepsAMessageWhoseFirstWordStartsWithItsSeverity"), [this]()
		{
			// The checked messages are the compiler's English text.
			BlueprintDslTest::FScopedEnglishMessages English;
			// A custom event named like a parent Blueprint's function fails with "<event name> name conflicts with a '<class>' function".
			UBlueprint* Parent = CreateActorBlueprint(TEXT("SeverityWordParent"));
			if (!TestNotNull(TEXT("the parent's function"), UBlueprintToolset::AddFunctionGraph(Parent, TEXT("ErrorHandler"), {})))
			{
				return;
			}
			UBlueprintToolset::CompileBlueprint(Parent, false);
			if (!TestNotNull(TEXT("the parent's class"), Parent->GeneratedClass.Get()))
			{
				return;
			}
			UBlueprint* Child = CreateTestBlueprint(TEXT("SeverityWordChild"), Parent->GeneratedClass);
			UEdGraph* Graph = EventGraph(Child);
			if (!TestNotNull(TEXT("the child's event graph"), Graph))
			{
				return;
			}
			check(Graph);
			UK2Node_CustomEvent* Event = NewObject<UK2Node_CustomEvent>(Graph);
			Event->CustomFunctionName = TEXT("ErrorHandler");
			Event->CreateNewGuid();
			Graph->AddNode(Event, false, false);
			Event->AllocateDefaultPins();
			AddExpectedErrorPlain(TEXT("name conflicts with"), EAutomationExpectedErrorFlags::Contains, -1);
			TArray<FString> Messages;
			const FString Error = CaptureError([&Messages, Child]() { Messages = UBlueprintToolset::CompileBlueprint(Child, false); });
			// Echoed as information: an assertion that quoted the compiler's text could be taken for an expected error.
			AddInfo(FString::Printf(TEXT("compile messages: %s"), *FString::Join(Messages, TEXT(" | "))));
			TestTrue(TEXT("the message keeps the event's whole name"),
				Messages.Contains(TEXT("Error: ErrorHandler name conflicts with a '") + Parent->GeneratedClass->GetName() + TEXT("' function")));
			TestTrue(TEXT("and so does the raised error"), Error.Contains(TEXT("Error: ErrorHandler name conflicts")));
		});
	});

	Describe(TEXT("NodeTypeLookup"), [this]()
	{
		It(TEXT("LooksUpNodeTypesInAGraphWhoseBlueprintHasNoClass"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("NoClass"));
			UEdGraph* Graph = EventGraph(Blueprint);
			if (!TestNotNull(TEXT("the event graph"), Graph))
			{
				return;
			}
			TGuardValue<TSubclassOf<UObject>> NoSkeleton(Blueprint->SkeletonGeneratedClass, nullptr);
			TGuardValue<TSubclassOf<UObject>> NoGenerated(Blueprint->GeneratedClass, nullptr);
			AddExpectedErrorPlain(TEXT("has no generated class"), EAutomationExpectedErrorFlags::Contains, -1);
			const TPair<const TCHAR*, TFunction<void()>> Lookups[] =
			{
				{ TEXT("FindNodeReferences"), [Graph]() { UBlueprintToolset::FindNodeReferences(Graph, TEXT("PrintString"), {}); } },
				{ TEXT("FindReferencesForPaletteEntry"), [Graph]() { UBlueprintToolset::FindReferencesForPaletteEntry(Graph, TEXT("Print String")); } },
				{ TEXT("GetNodeTypePins"), [Graph]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.PrintString")); } },
			};
			for (const TPair<const TCHAR*, TFunction<void()>>& Lookup : Lookups)
			{
				const FString Error = CaptureError(Lookup.Value);
				TestTrue(FString::Printf(TEXT("%s refuses, naming the missing class (got: %s)"), Lookup.Key, *Error), Error.Contains(TEXT("has no generated class")));
			}
		});
	});

	Describe(TEXT("GetDefaultObject/GetGraph/ListGraphs"), [this]()
	{
		It(TEXT("GetDefaultObject returns the generated class's CDO"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UObject* Cdo = UBlueprintToolset::GetDefaultObject(Blueprint);
			TestEqual(TEXT("Matches CDO"), Cdo, Blueprint->GeneratedClass->GetDefaultObject());
		});

		It(TEXT("GetGraph finds the event graph by name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::GetGraph(Blueprint, TEXT("EventGraph"));
			TestNotNull(TEXT("Found"), Graph);
		});

		It(TEXT("GetGraph raises and lists available graphs for an unknown name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FString Error = CaptureError([&]() { UBlueprintToolset::GetGraph(Blueprint, TEXT("NoSuchGraph")); });
			TestTrue(TEXT("Mentions available graphs"), Error.Contains(TEXT("Available graphs")));
			TestTrue(TEXT("Lists EventGraph"), Error.Contains(TEXT("EventGraph")));
		});

		It(TEXT("ListGraphs includes EventGraph and added function graphs"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			TArray<UEdGraph*> Graphs = UBlueprintToolset::ListGraphs(Blueprint);
			TestTrue(TEXT("Non-empty"), Graphs.Num() > 0);
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			Graphs = UBlueprintToolset::ListGraphs(Blueprint);
			bool bFound = false;
			for (UEdGraph* G : Graphs) { bFound |= (G->GetName() == TEXT("MyFunction")); }
			TestTrue(TEXT("Found new graph"), bFound);
		});
	});

	Describe(TEXT("DiffGraphs"), [this]()
	{
		It(TEXT("reports no differences when a graph is compared with itself"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
			const FBlueprintGraphDiff Diff = UBlueprintToolset::DiffGraphs(Graph, Graph);
			TestEqual(TEXT("No differences"), Diff.Differences.Num(), 0);
			TestEqual(TEXT("Every node is matched"), Diff.NodeMatches.Num(), Graph->Nodes.Num());
		});

		It(TEXT("reports a node that exists only in the new graph as added"), [this]()
		{
			UEdGraph* OldGraph = UBlueprintToolset::AddFunctionGraph(CreateActorBlueprint(TEXT("Old")), TEXT("MyFunction"), {});
			UEdGraph* NewGraph = UBlueprintToolset::AddFunctionGraph(CreateActorBlueprint(TEXT("New")), TEXT("MyFunction"), {});
			UEdGraphNode* PrintNode = PlaceNode(NewGraph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 0));

			const FBlueprintGraphDiff Diff = UBlueprintToolset::DiffGraphs(OldGraph, NewGraph);
			const FBlueprintGraphDifference* Added = Diff.Differences.FindByPredicate([](const FBlueprintGraphDifference& Difference)
			{
				return Difference.Kind == EBlueprintGraphDifferenceKind::NodeAdded;
			});
			if (TestNotNull(TEXT("Added difference"), Added))
			{
				check(Added);
				TestEqual(TEXT("New node"), Added->NewNode.Get(), PrintNode);
				TestNull(TEXT("No old node"), Added->OldNode.Get());
			}
		});

		It(TEXT("reports a node that exists only in the old graph as removed"), [this]()
		{
			UEdGraph* OldGraph = UBlueprintToolset::AddFunctionGraph(CreateActorBlueprint(TEXT("Old")), TEXT("MyFunction"), {});
			UEdGraph* NewGraph = UBlueprintToolset::AddFunctionGraph(CreateActorBlueprint(TEXT("New")), TEXT("MyFunction"), {});
			UEdGraphNode* PrintNode = PlaceNode(OldGraph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 0));

			const FBlueprintGraphDiff Diff = UBlueprintToolset::DiffGraphs(OldGraph, NewGraph);
			const FBlueprintGraphDifference* Removed = Diff.Differences.FindByPredicate([](const FBlueprintGraphDifference& Difference)
			{
				return Difference.Kind == EBlueprintGraphDifferenceKind::NodeRemoved;
			});
			if (TestNotNull(TEXT("Removed difference"), Removed))
			{
				check(Removed);
				TestEqual(TEXT("Old node"), Removed->OldNode.Get(), PrintNode);
				TestNull(TEXT("No new node"), Removed->NewNode.Get());
			}
		});

		It(TEXT("raises when either graph is null"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			TestFalse(TEXT("Null old graph raises"), CaptureError([&]() { UBlueprintToolset::DiffGraphs(nullptr, Graph); }).IsEmpty());
			TestFalse(TEXT("Null new graph raises"), CaptureError([&]() { UBlueprintToolset::DiffGraphs(Graph, nullptr); }).IsEmpty());
		});
	});

	// -------------------------------------------------------------------------
	// Function graphs / events
	// -------------------------------------------------------------------------

	Describe(TEXT("AddFunctionGraph/AddEvent/RemoveFunctionGraph"), [this]()
	{
		It(TEXT("adds a new function graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			TestNotNull(TEXT("Created"), Graph);
			TestNotNull(TEXT("Retrievable"), UBlueprintToolset::GetGraph(Blueprint, TEXT("MyFunction")));
		});

		It(TEXT("returns the existing graph on repeated calls"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* First = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UEdGraph* Second = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			TestEqual(TEXT("Same graph"), First, Second);
		});

		It(TEXT("rejects an inherited event-shape name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("ReceiveAnyDamage"), {}); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("overrides an inherited overridable function, idempotently"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Target;
			for (const FBlueprintFunctionInfo& F : UBlueprintToolset::ListFunctions(Blueprint))
			{
				if (!F.bIsImplemented) { Target = F.Name.ToString(); break; }
			}
			if (Target.IsEmpty()) { return; } // No overridable functions on this parent - nothing to test.
			UEdGraph* First = UBlueprintToolset::AddFunctionGraph(Blueprint, Target, {});
			TestNotNull(TEXT("Created override"), First);
			TestEqual(TEXT("Graph named after target"), First->GetName(), Target);
			UEdGraph* Second = UBlueprintToolset::AddFunctionGraph(Blueprint, Target, {});
			TestEqual(TEXT("Idempotent"), First, Second);
		});

		It(TEXT("AddEvent creates an override for an inherited event, idempotently"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraphNode* First = UBlueprintToolset::AddEvent(Blueprint, TEXT("ReceiveAnyDamage"), {});
			TestTrue(TEXT("Is K2Node_Event"), First->IsA<UK2Node_Event>());
			TestFalse(TEXT("Not a custom event"), First->IsA<UK2Node_CustomEvent>());
			UEdGraphNode* Second = UBlueprintToolset::AddEvent(Blueprint, TEXT("ReceiveAnyDamage"), {});
			TestEqual(TEXT("Idempotent"), First, Second);
		});

		It(TEXT("AddEvent creates a custom event from Custom|Name, preserving reserved characters, idempotently"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraphNode* Node = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Done%20Event"), {});
			if (!TestNotNull(TEXT("Created"), Node))
			{
				return;
			}
			TestTrue(TEXT("Is custom event"), Node->IsA<UK2Node_CustomEvent>());
			TestTrue(TEXT("Title contains exact name"), Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString().Contains(TEXT("Done%20Event")));
			TestEqual(TEXT("Idempotent"), UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Done%20Event"), {}), Node);
			TestEqual(TEXT("The bare name finds it too"), UBlueprintToolset::AddEvent(Blueprint, TEXT("Done%20Event"), {}), Node);
		});

		It(TEXT("AddEvent refuses a name that is neither an inherited nor an interface event"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const int32 NodesBefore = Graph->Nodes.Num();
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddEvent(Blueprint, TEXT("NotAnInheritedEvent"), {}); });
			TestTrue(TEXT("Names the event"), Error.Contains(TEXT("NotAnInheritedEvent")));
			TestTrue(TEXT("Points at the custom-event spelling"), Error.Contains(TEXT("Custom|NotAnInheritedEvent")));
			TestTrue(TEXT("Lists an inherited event"), Error.Contains(TEXT("ReceiveAnyDamage")));
			TestEqual(TEXT("Creates nothing"), Graph->Nodes.Num(), NodesBefore);
		});

		It(TEXT("AddEvent takes an entry reference as read back from a node"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraphNode* Node = UBlueprintToolset::AddEvent(Blueprint, TEXT("entry self.ReceiveAnyDamage"), FIntPoint(100, 200));
			if (!TestNotNull(TEXT("Created"), Node))
			{
				return;
			}
			TestTrue(TEXT("An override event"), Node->IsA<UK2Node_Event>() && !Node->IsA<UK2Node_CustomEvent>());
			TestEqual(TEXT("Reads back as the entry reference"), NodeInfo(Node).Reference, FString(TEXT("entry self.ReceiveAnyDamage")));
			TestEqual(TEXT("Placed where asked"), NodeInfo(Node).Position, FIntPoint(100, 200));
			TestEqual(TEXT("The bare name finds it"), UBlueprintToolset::AddEvent(Blueprint, TEXT("ReceiveAnyDamage"), {}), Node);
		});

		It(TEXT("AddEvent without a position places each new event clear of the graph's nodes"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* First = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|FirstPlaced"), {});
			UEdGraphNode* Second = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|SecondPlaced"), {});
			UEdGraphNode* Third = UBlueprintToolset::AddEvent(Blueprint, TEXT("ReceiveAnyDamage"), {});
			if (!TestNotNull(TEXT("First"), First) || !TestNotNull(TEXT("Second"), Second) || !TestNotNull(TEXT("Third"), Third))
			{
				return;
			}
			for (UEdGraphNode* Placed : { First, Second, Third })
			{
				const FIntPoint Pos = NodeInfo(Placed).Position;
				for (UEdGraphNode* Other : Graph->Nodes)
				{
					if (Other && Other != Placed)
					{
						TestFalse(FString::Printf(TEXT("%s at (%d,%d) does not sit on %s"), *Placed->GetName(), Pos.X, Pos.Y, *Other->GetName()),
							NodeInfo(Other).Position == Pos);
					}
				}
			}
		});

		It(TEXT("AddEvent rejects an inherited function-shape name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Target;
			for (const FBlueprintFunctionInfo& F : UBlueprintToolset::ListFunctions(Blueprint))
			{
				if (!F.bIsImplemented) { Target = F.Name.ToString(); break; }
			}
			if (Target.IsEmpty()) { return; }
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddEvent(Blueprint, Target, {}); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("RemoveFunctionGraph removes a function graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("MyFunction"));
			for (UEdGraph* G : UBlueprintToolset::ListGraphs(Blueprint))
			{
				TestNotEqual(TEXT("Removed"), G->GetName(), FString(TEXT("MyFunction")));
			}
		});

		It(TEXT("AddFunctionGraph after RemoveFunctionGraph reuses the removed function's name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Fire"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("Fire"));
			UEdGraph* Readded = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Fire"), {});
			TestEqual(TEXT("Same name"), Readded ? Readded->GetName() : FString(), FString(TEXT("Fire")));
		});

		It(TEXT("a function added to a function library has a world context"), [this]()
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
			UBlueprint* Library = Cast<UBlueprint>(AssetTools.CreateAsset(FTestAssetSandbox::UniqueName(TEXT("BFL_BlueprintToolsetTest")),
				Sandbox->Folder(), UBlueprint::StaticClass(), NewObject<UBlueprintFunctionLibraryFactory>()));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}
			TestEqual(TEXT("Function library type"), Library->BlueprintType, BPTYPE_FunctionLibrary);
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Library, TEXT("LibraryFunction"), {});
			TArray<UEdGraphNode*> Entries = UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass());
			const UK2Node_FunctionEntry* Entry = Entries.IsEmpty() ? nullptr : Cast<UK2Node_FunctionEntry>(Entries[0]);
			TestTrue(TEXT("Entry has the world context pin"), Entry && Entry->GetAutoWorldContextPin() != nullptr);

			// A call that needs a world context compiles only if the library function supplies one.
			UEdGraphNode* Call = PlaceNode(Graph, TEXT("GameplayStatics.GetPlayerController"), FIntPoint(300, 0));
			TestNotNull(TEXT("Call node"), Call);
			const FString Error = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Library, false); });
			TestEqual(TEXT("Compiles"), Error, FString());
		});

		It(TEXT("ListEvents surfaces inherited unimplemented events"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			bool bFound = false, bImplemented = true;
			for (const FBlueprintFunctionInfo& E : UBlueprintToolset::ListEvents(Blueprint))
			{
				if (E.Name.ToString() == TEXT("ReceiveAnyDamage")) { bFound = true; bImplemented = E.bIsImplemented; }
			}
			TestTrue(TEXT("Found"), bFound);
			TestFalse(TEXT("Not implemented yet"), bImplemented);
		});

		It(TEXT("ListFunctions returns FBlueprintFunctionInfo entries"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			TestTrue(TEXT("Non-empty"), UBlueprintToolset::ListFunctions(Blueprint).Num() > 0);
		});
	});

	// -------------------------------------------------------------------------
	// Function / dispatcher params
	// -------------------------------------------------------------------------

	Describe(TEXT("AddFunctionParam/RemoveFunctionParam"), [this]()
	{
		It(TEXT("adds an input and output param, settable and queryable"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintPinID InPin = UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("float"), true, {});
			SetValue(InPin, TEXT("1.0"));
			TArray<UEdGraphNode*> Nodes = UBlueprintToolset::FindNodes(Graph);
			FBlueprintNodeInfo Info0 = NodeInfo(Nodes[0]);
			FBlueprintPinInfo MyInput = FindPin(Info0, TEXT("MyInput"), false);
			TestEqual(TEXT("Value set"), MyInput.Value, FString(TEXT("1.0")));
			FBlueprintPinID OutPin = UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyOutput"), TEXT("float"), false, {});
			Nodes = UBlueprintToolset::FindNodes(Graph);
			FBlueprintNodeInfo Info1 = NodeInfo(Nodes[1]);
			TestFalse(TEXT("Output pin present"), FindPin(Info1, TEXT("MyOutput"), true).Name.IsEmpty());
		});

		It(TEXT("removes an input and output param"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("float"), true, {});
			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("MyInput"), true);
			FBlueprintNodeInfo Info0 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[0]);
			TestTrue(TEXT("Input pin gone"), FindPin(Info0, TEXT("MyInput"), false).Name.IsEmpty());

			UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyOutput"), TEXT("float"), false, {});
			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("MyOutput"), false);
			FBlueprintNodeInfo Info1 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[1]);
			TestTrue(TEXT("Output pin gone"), FindPin(Info1, TEXT("MyOutput"), true).Name.IsEmpty());
		});

		It(TEXT("RemoveFunctionParam refuses a param the override inherits, leaving callers and the pin as they were"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("ParamParent"));
			UEdGraph* Base = UBlueprintToolset::AddFunctionGraph(Parent, TEXT("Scale"), {});
			UBlueprintToolset::AddFunctionParam(Base, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Base, TEXT("Doubled"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("ParamChild"), Parent->GeneratedClass);
			UEdGraph* Override = FBlueprintEditorUtils::CreateNewGraph(Child, TEXT("Scale"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Child, Override, /*bIsUserCreated*/ false, Parent->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Child, false);
			UK2Node* Entry = Cast<UK2Node>(UBlueprintToolset::FindNodes(Override, FString(), UK2Node_FunctionEntry::StaticClass())[0]);
			if (!TestNotNull(TEXT("The override's entry"), Entry) || !TestNotNull(TEXT("which shows the inherited param"), Entry->FindPin(TEXT("Amount"), EGPD_Output)))
			{
				return;
			}
			UK2Node* First = Cast<UK2Node>(PlaceNode(EventGraph(Child), TEXT("self.Scale"), FIntPoint(0, 300)));
			UK2Node* Second = Cast<UK2Node>(PlaceNode(EventGraph(Child), TEXT("self.Scale"), FIntPoint(400, 300)));
			if (!TestNotNull(TEXT("First call"), First) || !TestNotNull(TEXT("Second call"), Second))
			{
				return;
			}
			SetValue(FindPin(NodeInfo(First), TEXT("Amount"), true).PinId, TEXT("5"));
			Connect(FindPin(NodeInfo(First), TEXT("Doubled"), false).PinId, FindPin(NodeInfo(Second), TEXT("Amount"), true).PinId);

			const FString Error = CaptureError([Override]() { UBlueprintToolset::RemoveFunctionParam(Override, TEXT("Amount"), true); });
			TestTrue(FString::Printf(TEXT("Refused, saying the param is inherited and where to change it (got: %s)"), *Error),
				Error.Contains(TEXT("\"Amount\"")) && Error.Contains(TEXT("inherited from the overridden base function")) && Error.Contains(Parent->GeneratedClass->GetName()));
			TestNotNull(TEXT("The override keeps the pin"), Entry->FindPin(TEXT("Amount"), EGPD_Output));
			const UEdGraphPin* FirstAmount = First->FindPin(TEXT("Amount"), EGPD_Input);
			TestTrue(TEXT("The first call keeps its value"), FirstAmount && !FirstAmount->bOrphanedPin && FirstAmount->DefaultValue == TEXT("5"));
			const UEdGraphPin* SecondAmount = Second->FindPin(TEXT("Amount"), EGPD_Input);
			TestTrue(TEXT("The second call keeps its link"), SecondAmount && SecondAmount->LinkedTo.Num() == 1 && SecondAmount->LinkedTo[0]->GetOwningNode() == First);
			TestTrue(TEXT("The base function keeps the param"), UBlueprintToolset::ParamNameExists(Base, TEXT("Amount"), true));
		});
		It(TEXT("AddFunctionParam keeps an unrelated orphaned pin on the terminal and its link"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Scale"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UK2Node* Entry = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0]);
			UK2Node* ToText = Cast<UK2Node>(PlaceNode(Graph, TEXT("KismetStringLibrary.Conv_IntToString"), FIntPoint(300, 200)));
			UEdGraphPin* In = ToText ? ToText->FindPin(TEXT("InInt"), EGPD_Input) : nullptr;
			if (!TestNotNull(TEXT("Entry"), Entry) || !TestNotNull(TEXT("Conversion input"), In))
			{
				return;
			}
			check(ToText); // In is only found through ToText
			// A pin the entry kept as an orphan with its link, as a referenced type change leaves one.
			UEdGraphPin* Orphan = Entry->CreatePin(EGPD_Output, UEdGraphSchema_K2::PC_Int, TEXT("Stale"));
			Orphan->bOrphanedPin = true;
			Orphan->MakeLinkTo(In);

			TestEqual(TEXT("Adds without raising"), CaptureError([Graph]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Extra"), TEXT("int"), true, {}); }), FString());
			TestNotNull(TEXT("The new param is on the entry"), Entry->FindPin(TEXT("Extra"), EGPD_Output));
			const UEdGraphPin* Kept = Entry->FindPin(TEXT("Stale"), EGPD_Output);
			TestTrue(TEXT("The unrelated orphaned pin is kept"), Kept && Kept->bOrphanedPin);
			TestTrue(TEXT("with its link"), Kept && Kept->LinkedTo.Num() == 1 && Kept->LinkedTo[0] == ToText->FindPin(TEXT("InInt"), EGPD_Input));
		});

		It(TEXT("RemoveFunctionParam breaks every caller's and the body's links to the removed param cleanly (UE-404388)"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Scale"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Other"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Doubled"), TEXT("int"), false, {});
			UK2Node* Entry = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0]);
			UK2Node* Result = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionResult::StaticClass())[0]);
			Connect(FindPin(NodeInfo(Entry), TEXT("Amount"), false).PinId, FindPin(NodeInfo(Result), TEXT("Doubled"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Events = EventGraph(Blueprint);
			UK2Node* First = Cast<UK2Node>(PlaceNode(Events, TEXT("self.Scale"), FIntPoint(0, 300)));
			UK2Node* Second = Cast<UK2Node>(PlaceNode(Events, TEXT("self.Scale"), FIntPoint(400, 300)));
			if (!TestNotNull(TEXT("First call"), First) || !TestNotNull(TEXT("Second call"), Second))
			{
				return;
			}
			SetValue(FindPin(NodeInfo(First), TEXT("Amount"), true).PinId, TEXT("5"));
			Connect(FindPin(NodeInfo(First), TEXT("Doubled"), false).PinId, FindPin(NodeInfo(Second), TEXT("Amount"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("Amount"), true);
			TestNull(TEXT("The entry has no Amount pin"), Entry->FindPin(TEXT("Amount")));
			TestEqual(TEXT("The body's link from Amount is gone"), Result->FindPin(TEXT("Doubled"))->LinkedTo.Num(), 0);
			TestNull(TEXT("The first call has no Amount pin, not even an orphan"), First->FindPin(TEXT("Amount")));
			TestNull(TEXT("The wired call has no Amount pin, not even an orphan"), Second->FindPin(TEXT("Amount")));
			const UEdGraphPin* FirstOut = First->FindPin(TEXT("Doubled"));
			TestTrue(TEXT("The first call's output no longer feeds the removed input"), FirstOut && FirstOut->LinkedTo.IsEmpty());
			TestTrue(TEXT("The kept input stays on the calls"), First->FindPin(TEXT("Other")) != nullptr && Second->FindPin(TEXT("Other")) != nullptr);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Compiles after the input goes"), static_cast<int32>(Blueprint->Status), static_cast<int32>(BS_UpToDate));

			Connect(FindPin(NodeInfo(First), TEXT("Doubled"), false).PinId, FindPin(NodeInfo(Second), TEXT("Other"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("Doubled"), false);
			TestNull(TEXT("The first call has no Doubled pin, not even an orphan"), First->FindPin(TEXT("Doubled")));
			const UEdGraphPin* SecondOther = Second->FindPin(TEXT("Other"));
			TestTrue(TEXT("The input the removed output fed is unwired"), SecondOther && SecondOther->LinkedTo.IsEmpty());
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Compiles after the output goes"), static_cast<int32>(Blueprint->Status), static_cast<int32>(BS_UpToDate));

			// UE-397188: recreating the return param gives every caller the pin back, and they compile wired to it.
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Doubled"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const UEdGraphPin* Recreated = First->FindPin(TEXT("Doubled"));
			if (!TestTrue(TEXT("The call has the recreated output"), Recreated && !Recreated->bOrphanedPin))
			{
				return;
			}
			Connect(FindPin(NodeInfo(First), TEXT("Doubled"), false).PinId, FindPin(NodeInfo(Second), TEXT("Other"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Compiles wired to the recreated output"), static_cast<int32>(Blueprint->Status), static_cast<int32>(BS_UpToDate));
		});

		It(TEXT("removing a missing param raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			const FString Error = CaptureError([&]() { UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("DoesNotExist"), true); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("raises when the engine renames a new output pin to avoid colliding with a compiled input of the same name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("X"), TEXT("float"), true, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			const FString Error = CaptureError([&]()
			{
				UBlueprintToolset::AddFunctionParam(Graph, TEXT("X"), TEXT("float"), false, {});
			});
			TestTrue(TEXT("Raises when the added pin can't be found by its original name"),
				Error.Contains(TEXT("could not find a pin")));
		});

		It(TEXT("re-adding a removed input or output keeps its name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Speed"), TEXT("float"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Result"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("Speed"), true);
			UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("Result"), false);

			FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Speed"), TEXT("int"), true, {}); });
			TestEqual(TEXT("Input re-added without error"), Error, FString());
			Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Result"), TEXT("float"), false, {}); });
			TestEqual(TEXT("Output re-added without error"), Error, FString());
			TArray<FString> Inputs;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Graph, true)) { Inputs.Add(Pin.Name); }
			TArray<FString> Outputs;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Graph, false)) { Outputs.Add(Pin.Name); }
			TestEqual(TEXT("Inputs"), Inputs, TArray<FString>({ TEXT("Speed") }));
			TestEqual(TEXT("Outputs"), Outputs, TArray<FString>({ TEXT("Result") }));
		});

		It(TEXT("RenameFunctionParam renames an input and an output, and a call keeps its value under the new name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Scale"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Other"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Doubled"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraphNode* Call = PlaceNode(EventGraph(Blueprint), TEXT("self.Scale"), FIntPoint(0, 300));
			if (!TestNotNull(TEXT("Call node"), Call))
			{
				return;
			}
			SetValue(FindPin(NodeInfo(Call), TEXT("Amount"), true).PinId, TEXT("5"));

			UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Amount"), TEXT("Count"), true);
			UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Doubled"), TEXT("Result"), false);
			const FString CompileError = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("Compiles"), CompileError, FString());
			TArray<FString> Inputs;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Graph, true)) { Inputs.Add(Pin.Name); }
			TestEqual(TEXT("Inputs"), Inputs, TArray<FString>({ TEXT("Count"), TEXT("Other") }));
			TestFalse(TEXT("Output renamed"), FindPin(NodeInfo(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionResult::StaticClass())[0]), TEXT("Result"), true).Name.IsEmpty());
			TestEqual(TEXT("Call keeps the value"), FindPin(NodeInfo(Call), TEXT("Count"), true).Value, FString(TEXT("5")));
			TestFalse(TEXT("Call has the renamed output"), FindPin(NodeInfo(Call), TEXT("Result"), false).Name.IsEmpty());

			FString Error = CaptureError([&]() { UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Count"), TEXT("Other"), true); });
			TestTrue(TEXT("A taken name is refused"), Error.Contains(TEXT("\"Other\" is already the name")));
			Error = CaptureError([&]() { UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Missing"), TEXT("Other"), true); });
			TestTrue(TEXT("A missing param is named"), Error.Contains(TEXT("\"Missing\" does not exist")));
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnScaled"));
			UBlueprintToolset::AddFunctionParam(Dispatcher, TEXT("Amount"), TEXT("int"), true, {});
			Error = CaptureError([&]() { UBlueprintToolset::RenameFunctionParam(Dispatcher, TEXT("Amount"), TEXT("Count"), true); });
			TestTrue(TEXT("A dispatcher is refused"), Error.Contains(TEXT("is an event dispatcher")));
		});

		It(TEXT("RenameFunctionParam refuses a name an orphaned pin of a call already has, and renames nothing"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Scale"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node* Call = Cast<UK2Node>(PlaceNode(EventGraph(Blueprint), TEXT("self.Scale"), FIntPoint(0, 300)));
			if (!TestNotNull(TEXT("Call node"), Call))
			{
				return;
			}
			SetValue(FindPin(NodeInfo(Call), TEXT("Amount"), true).PinId, TEXT("5"));
			// A call keeps a removed param's pin as an orphan while it holds a value.
			UEdGraphPin* Orphan = Call->CreatePin(EGPD_Input, UEdGraphSchema_K2::PC_Int, TEXT("Count"));
			Orphan->bOrphanedPin = true;
			Orphan->DefaultValue = TEXT("9");

			const FString Error = CaptureError([Graph]() { UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Amount"), TEXT("Count"), true); });
			TestTrue(FString::Printf(TEXT("The orphaned pin is named in the refusal (got: %s)"), *Error), Error.Contains(TEXT("orphaned pin \"Count\"")));
			TArray<FString> Inputs;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Graph, true)) { Inputs.Add(Pin.Name); }
			TestEqual(TEXT("The param keeps its name"), Inputs, TArray<FString>({ TEXT("Amount") }));
			const UEdGraphPin* AmountPin = Call->FindPin(TEXT("Amount"));
			TestTrue(TEXT("The call keeps Amount and its value"), AmountPin && !AmountPin->bOrphanedPin && AmountPin->DefaultValue == TEXT("5"));
		});
		It(TEXT("RenameFunctionParam renames the param's getters but not a read of a same-named member on another object"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Follow"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Speed"), TEXT("int"), true, {});
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Speed"), FEdGraphPinType(UEdGraphSchema_K2::PC_Int, NAME_None, nullptr, EPinContainerType::None, false, FEdGraphTerminalType()));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UClass* Class = Blueprint->GeneratedClass;
			// A getter of the param as the palette places one: a local member scoped to the function.
			UK2Node_VariableGet* ParamGetter = SpawnNode<UK2Node_VariableGet>(Graph,
				[Graph](UK2Node_VariableGet* Node) { Node->VariableReference.SetLocalMember(TEXT("Speed"), Graph->GetName(), FGuid()); });
			UK2Node_VariableGet* OtherObjectGetter = SpawnNode<UK2Node_VariableGet>(Graph,
				[Class](UK2Node_VariableGet* Node) { Node->VariableReference.SetExternalMember(TEXT("Speed"), Class); });

			TestEqual(TEXT("Renames without raising"), CaptureError([Graph]() { UBlueprintToolset::RenameFunctionParam(Graph, TEXT("Speed"), TEXT("Pace"), true); }), FString());
			TestEqual(TEXT("The param's getter follows"), ParamGetter->GetVarName(), FName(TEXT("Pace")));
			TestEqual(TEXT("The other object's member read keeps its name"), OtherObjectGetter->GetVarName(), FName(TEXT("Speed")));
			TestFalse(TEXT("The other object's member read is not made external to a param"), OtherObjectGetter->VariableReference.IsSelfContext());
		});
		It(TEXT("SetFunctionParamType retypes an input and an output, on the function and on its calls"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Convert"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Converted"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node* Call = Cast<UK2Node>(PlaceNode(EventGraph(Blueprint), TEXT("self.Convert"), FIntPoint(0, 300)));
			if (!TestNotNull(TEXT("Call node"), Call))
			{
				return;
			}

			UBlueprintToolset::SetFunctionParamType(Graph, TEXT("Amount"), TEXT("float"), true, {});
			FBlueprintFunctionParamOptions ArrayOptions;
			ArrayOptions.ContainerType = EBlueprintContainerType::Array;
			UBlueprintToolset::SetFunctionParamType(Graph, TEXT("Converted"), TEXT("string"), false, ArrayOptions);
			const FString CompileError = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("Compiles"), CompileError, FString());
			const UEdGraphPin* EntryPin = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0])->FindPin(TEXT("Amount"));
			TestTrue(TEXT("Entry input is a float"), EntryPin && EntryPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
			const UEdGraphPin* CallInput = Call->FindPin(TEXT("Amount"));
			TestTrue(TEXT("Call input is a float"), CallInput && CallInput->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
			const UEdGraphPin* CallOutput = Call->FindPin(TEXT("Converted"));
			TestTrue(TEXT("Call output is a string array"), CallOutput && CallOutput->PinType.PinCategory == UEdGraphSchema_K2::PC_String && CallOutput->PinType.IsArray());

			const FString Error = CaptureError([&]() { UBlueprintToolset::SetFunctionParamType(Graph, TEXT("Amount"), TEXT("NoSuchType"), true, {}); });
			TestTrue(TEXT("An unknown type is named"), Error.Contains(TEXT("Unknown type \"NoSuchType\"")));
		});

		It(TEXT("MoveFunctionParam reorders inputs on the function and on its calls, which keep their values"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Mix"), {});
			for (const TCHAR* Name : { TEXT("A"), TEXT("B"), TEXT("C") })
			{
				UBlueprintToolset::AddFunctionParam(Graph, Name, TEXT("int"), true, {});
			}
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraphNode* Call = PlaceNode(EventGraph(Blueprint), TEXT("self.Mix"), FIntPoint(0, 300));
			if (!TestNotNull(TEXT("Call node"), Call))
			{
				return;
			}
			SetValue(FindPin(NodeInfo(Call), TEXT("A"), true).PinId, TEXT("1"));
			SetValue(FindPin(NodeInfo(Call), TEXT("C"), true).PinId, TEXT("3"));

			UBlueprintToolset::MoveFunctionParam(Graph, TEXT("C"), 0, true);
			const FString CompileError = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("Compiles"), CompileError, FString());
			TArray<FString> Inputs;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Graph, true)) { Inputs.Add(Pin.Name); }
			TestEqual(TEXT("Function order"), Inputs, TArray<FString>({ TEXT("C"), TEXT("A"), TEXT("B") }));
			TArray<FString> CallInputs;
			for (const FBlueprintPinInfo& Pin : NodeInfo(Call).InputPins)
			{
				if (Pin.Name.Len() == 1)
				{
					CallInputs.Add(Pin.Name);
				}
			}
			TestEqual(TEXT("Call order"), CallInputs, TArray<FString>({ TEXT("C"), TEXT("A"), TEXT("B") }));
			TestEqual(TEXT("C keeps its value"), FindPin(NodeInfo(Call), TEXT("C"), true).Value, FString(TEXT("3")));
			TestEqual(TEXT("A keeps its value"), FindPin(NodeInfo(Call), TEXT("A"), true).Value, FString(TEXT("1")));

			const FString Error = CaptureError([&]() { UBlueprintToolset::MoveFunctionParam(Graph, TEXT("A"), 3, true); });
			TestTrue(TEXT("Out of range names the order"), Error.Contains(TEXT("out of range")) && Error.Contains(TEXT("C, A, B")));
		});

		It(TEXT("adds struct input and output params"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddStructFunctionParam(Graph, TEXT("MyHitInput"), TBaseStructure<FHitResult>::Get(), true, {});
			FBlueprintNodeInfo Info0 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[0]);
			TestFalse(TEXT("Output pin present"), FindPin(Info0, TEXT("MyHitInput"), false).Name.IsEmpty());
			UBlueprintToolset::AddStructFunctionParam(Graph, TEXT("MyHitOutput"), TBaseStructure<FHitResult>::Get(), false, {});
			FBlueprintNodeInfo Info1 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[1]);
			TestFalse(TEXT("Input pin present"), FindPin(Info1, TEXT("MyHitOutput"), true).Name.IsEmpty());
		});

		It(TEXT("adds object reference input and output params"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddObjectFunctionParam(Graph, TEXT("MyActorInput"), AActor::StaticClass(), true, {});
			FBlueprintNodeInfo Info0 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[0]);
			const FBlueprintPinInfo In = FindPin(Info0, TEXT("MyActorInput"), false);
			TestEqual(TEXT("Type id"), In.TypeId, FString(TEXT("Actor Object Reference")));
			UBlueprintToolset::AddObjectFunctionParam(Graph, TEXT("MyActorOutput"), AActor::StaticClass(), false, {});
			FBlueprintNodeInfo Info1 = NodeInfo(UBlueprintToolset::FindNodes(Graph)[1]);
			const FBlueprintPinInfo Out = FindPin(Info1, TEXT("MyActorOutput"), true);
			TestEqual(TEXT("Type id"), Out.TypeId, FString(TEXT("Actor Object Reference")));
		});

		It(TEXT("re-adding a param with the same name and type is idempotent (plain, struct, object)"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintPinID First = UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("float"), true, {});
			FBlueprintPinID Again = UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("float"), true, {});
			TestEqual(TEXT("Same pin index"), Again.IndexId, First.IndexId);

			UEdGraph* Graph2 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction2"), {});
			FBlueprintPinID FirstS = UBlueprintToolset::AddStructFunctionParam(Graph2, TEXT("MyHit"), TBaseStructure<FHitResult>::Get(), true, {});
			FBlueprintPinID AgainS = UBlueprintToolset::AddStructFunctionParam(Graph2, TEXT("MyHit"), TBaseStructure<FHitResult>::Get(), true, {});
			TestEqual(TEXT("Same struct pin index"), AgainS.IndexId, FirstS.IndexId);

			UEdGraph* Graph3 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction3"), {});
			FBlueprintPinID FirstO = UBlueprintToolset::AddObjectFunctionParam(Graph3, TEXT("MyActor"), AActor::StaticClass(), true, {});
			FBlueprintPinID AgainO = UBlueprintToolset::AddObjectFunctionParam(Graph3, TEXT("MyActor"), AActor::StaticClass(), true, {});
			TestEqual(TEXT("Same object pin index"), AgainO.IndexId, FirstO.IndexId);
		});

		It(TEXT("name conflict with a different type raises, naming both types"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("float"), true, {});
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyInput"), TEXT("int"), true, {}); });
			TestTrue(TEXT("Names param"), Error.Contains(TEXT("MyInput")));
			TestTrue(TEXT("Names existing type"), Error.Contains(TEXT("already exists as")));
		});

		It(TEXT("passing-mode change on an existing param raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Handler"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Value"), TEXT("string"), true, {});
			FBlueprintFunctionParamOptions Options;
			Options.bPassByReference = true;
			Options.bIsConst = true;
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Value"), TEXT("string"), true, Options); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("is_const without pass_by_reference raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Handler"), {});
			FBlueprintFunctionParamOptions Options;
			Options.bIsConst = true;
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Value"), TEXT("string"), true, Options); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("pass_by_reference on an output param raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Handler"), {});
			FBlueprintFunctionParamOptions Options;
			Options.bPassByReference = true;
			Options.bIsConst = true;
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Value"), TEXT("string"), false, Options); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("pass_by_reference on a dispatcher param raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* SigGraph = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged"));
			FBlueprintFunctionParamOptions Options;
			Options.bPassByReference = true;
			Options.bIsConst = true;
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Value"), TEXT("string"), true, Options); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("array/set/map container params"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintFunctionParamOptions ArrayOpt; ArrayOpt.ContainerType = EBlueprintContainerType::Array;
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("MyIntArray"), TEXT("int"), true, ArrayOpt);
			FBlueprintNodeInfo Info = NodeInfo(UBlueprintToolset::FindNodes(Graph)[0]);
			TestTrue(TEXT("Array type"), FindPin(Info, TEXT("MyIntArray"), false).TypeId.Contains(TEXT("Array")));

			UEdGraph* Graph2 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction2"), {});
			FBlueprintFunctionParamOptions SetOpt; SetOpt.ContainerType = EBlueprintContainerType::Set;
			UBlueprintToolset::AddFunctionParam(Graph2, TEXT("MyIntSet"), TEXT("int"), true, SetOpt);
			FBlueprintNodeInfo Info2 = NodeInfo(UBlueprintToolset::FindNodes(Graph2)[0]);
			TestTrue(TEXT("Set type"), FindPin(Info2, TEXT("MyIntSet"), false).TypeId.Contains(TEXT("Set")));

			UEdGraph* Graph3 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction3"), {});
			FBlueprintFunctionParamOptions MapOpt; MapOpt.ContainerType = EBlueprintContainerType::Map;
			UBlueprintToolset::AddFunctionParam(Graph3, TEXT("MyIntMap"), TEXT("int"), true, MapOpt);
			FBlueprintNodeInfo Info3 = NodeInfo(UBlueprintToolset::FindNodes(Graph3)[0]);
			TestTrue(TEXT("Map type"), FindPin(Info3, TEXT("MyIntMap"), false).TypeId.Contains(TEXT("Map")));

			UEdGraph* Graph4 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction4"), {});
			UBlueprintToolset::AddStructFunctionParam(Graph4, TEXT("MyHitArray"), TBaseStructure<FHitResult>::Get(), true, ArrayOpt);
			FBlueprintNodeInfo Info4 = NodeInfo(UBlueprintToolset::FindNodes(Graph4)[0]);
			TestTrue(TEXT("Struct array type"), FindPin(Info4, TEXT("MyHitArray"), false).TypeId.Contains(TEXT("Array")));

			UEdGraph* Graph5 = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction5"), {});
			UBlueprintToolset::AddObjectFunctionParam(Graph5, TEXT("MyActorArray"), AActor::StaticClass(), true, ArrayOpt);
			FBlueprintNodeInfo Info5 = NodeInfo(UBlueprintToolset::FindNodes(Graph5)[0]);
			TestTrue(TEXT("Object array type"), FindPin(Info5, TEXT("MyActorArray"), false).TypeId.Contains(TEXT("Array")));
		});

		It(TEXT("SetFunctionParamTypeRefusesUnhashableSetInEveryForm"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TakeSet"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Result"), TEXT("int"), false, {});
			FBlueprintFunctionParamOptions SetOpt;
			SetOpt.ContainerType = EBlueprintContainerType::Set;
			FBlueprintFunctionParamOptions ByRefSetOpt = SetOpt;
			ByRefSetOpt.bPassByReference = true;
			struct FCase
			{
				const TCHAR* Type;
				FBlueprintFunctionParamOptions Options;
				bool bInput;
			};
			const FCase Cases[] = {
				{ TEXT("Set of Boolean"), {}, true },
				{ TEXT("Set of Text"), {}, false },
				{ TEXT("text"), SetOpt, true },
				{ TEXT("bool"), ByRefSetOpt, true },
				{ TEXT("bool"), SetOpt, false },
			};
			for (const FCase& Case : Cases)
			{
				const TCHAR* Param = Case.bInput ? TEXT("Amount") : TEXT("Result");
				const FString Error = CaptureError([Graph, &Case, Param]() { UBlueprintToolset::SetFunctionParamType(Graph, Param, Case.Type, Case.bInput, Case.Options); });
				TestTrue(FString::Printf(TEXT("%s for %s is refused (got: %s)"), Case.Type, Param, *Error), Error.Contains(TEXT("to be hashed as a set element")));
			}
			const UEdGraphPin* AmountPin = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0])->FindPin(TEXT("Amount"));
			TestTrue(TEXT("Amount is still a plain integer"), AmountPin && AmountPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Int && !AmountPin->PinType.IsContainer());
			const UEdGraphPin* ResultPin = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionResult::StaticClass())[0])->FindPin(TEXT("Result"));
			TestTrue(TEXT("Result is still a plain integer"), ResultPin && ResultPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Int && !ResultPin->PinType.IsContainer());
		});
		It(TEXT("RefusesUnhashableSetFromContainerType"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TakeFlags"), {});
			FBlueprintFunctionParamOptions SetOpt;
			SetOpt.ContainerType = EBlueprintContainerType::Set;
			const FString AddError = CaptureError([Graph, &SetOpt]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Flags"), TEXT("bool"), true, SetOpt); });
			TestTrue(FString::Printf(TEXT("AddFunctionParam refuses with the type-text wording (got: %s)"), *AddError),
				AddError.Contains(TEXT("Type \"Set of Boolean\" needs Boolean to be hashed as a set element")));
			FBlueprintNodeInfo Info = NodeInfo(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0]);
			TestTrue(TEXT("no Flags param was added"), FindPin(Info, TEXT("Flags"), false).Name.IsEmpty());

			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Amount"), TEXT("int"), true, {});
			const FString SetTypeError = CaptureError([Graph, &SetOpt]() { UBlueprintToolset::SetFunctionParamType(Graph, TEXT("Amount"), TEXT("bool"), true, SetOpt); });
			TestTrue(FString::Printf(TEXT("SetFunctionParamType refuses with the type-text wording (got: %s)"), *SetTypeError),
				SetTypeError.Contains(TEXT("Type \"Set of Boolean\" needs Boolean to be hashed as a set element")));
			const UEdGraphPin* AmountPin = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0])->FindPin(TEXT("Amount"));
			TestTrue(TEXT("Amount is still an integer"), AmountPin && AmountPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Int && !AmountPin->PinType.IsContainer());

			const FString NameSetError = CaptureError([Graph, &SetOpt]() { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Tags"), TEXT("name"), true, SetOpt); });
			TestEqual(TEXT("a set of Name is accepted"), NameSetError, FString());
			const UEdGraphPin* TagsPin = Cast<UK2Node>(UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0])->FindPin(TEXT("Tags"));
			TestTrue(TEXT("Tags is a set of Name"), TagsPin && TagsPin->PinType.IsSet() && TagsPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Name);
			const FString CompileError = CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("compiles"), CompileError, FString());
			TestEqual(TEXT("up to date"), Blueprint->Status, BS_UpToDate);
		});
	});

	Describe(TEXT("Event dispatcher params via the graph API"), [this]()
	{
		It(TEXT("adds, lists, idempotently re-adds, and removes dispatcher params; rejects output params"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* SigGraph = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged"));
			UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Location"), TEXT("Vector"), true, {});
			UBlueprintToolset::AddStructFunctionParam(SigGraph, TEXT("Hit"), TBaseStructure<FHitResult>::Get(), true, {});
			UBlueprintToolset::AddObjectFunctionParam(SigGraph, TEXT("Target"), AActor::StaticClass(), true, {});
			TArray<UEdGraphNode*> Nodes = UBlueprintToolset::FindNodes(SigGraph);
			FBlueprintNodeInfo Info = NodeInfo(Nodes[0]);
			for (const TCHAR* Name : {TEXT("Amount"), TEXT("Location"), TEXT("Hit"), TEXT("Target")})
			{
				TestFalse(FString::Printf(TEXT("Has %s"), Name), FindPin(Info, Name, false).Name.IsEmpty());
			}
			// Idempotent re-add.
			UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Amount"), TEXT("int"), true, {});
			// Conflicting type raises.
			FString Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Amount"), TEXT("float"), true, {}); });
			TestFalse(TEXT("Conflict raises"), Error.IsEmpty());
			// Output param rejected.
			Error = CaptureError([&]() { UBlueprintToolset::AddFunctionParam(SigGraph, TEXT("Out"), TEXT("int"), false, {}); });
			TestFalse(TEXT("Output rejected"), Error.IsEmpty());
			// Remove.
			UBlueprintToolset::RemoveFunctionParam(SigGraph, TEXT("Amount"), true);
			Nodes = UBlueprintToolset::FindNodes(SigGraph);
			Info = NodeInfo(Nodes[0]);
			TestTrue(TEXT("Amount removed"), FindPin(Info, TEXT("Amount"), false).Name.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::RemoveFunctionParam(SigGraph, TEXT("Amount"), true); });
			TestFalse(TEXT("Re-remove raises"), Error.IsEmpty());
		});

		It(TEXT("event dispatchers add/list/remove; remove_function_graph works for them"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			TestEqual(TEXT("None initially"), UBlueprintToolset::ListEventDispatchers(Blueprint).Num(), 0);
			UEdGraph* Sig = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged"));
			TestEqual(TEXT("Named OnDamaged"), Sig->GetName(), FString(TEXT("OnDamaged")));
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnHealed"));
			TArray<FString> Names;
			for (UEdGraph* G : UBlueprintToolset::ListEventDispatchers(Blueprint)) { Names.Add(G->GetName()); }
			TestTrue(TEXT("Has OnDamaged"), Names.Contains(TEXT("OnDamaged")));
			TestTrue(TEXT("Has OnHealed"), Names.Contains(TEXT("OnHealed")));
			FString Error = CaptureError([&]() { UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged")); });
			TestFalse(TEXT("Duplicate add raises"), Error.IsEmpty());
			UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("OnDamaged"));
			Names.Reset();
			for (UEdGraph* G : UBlueprintToolset::ListEventDispatchers(Blueprint)) { Names.Add(G->GetName()); }
			TestFalse(TEXT("Removed"), Names.Contains(TEXT("OnDamaged")));
			Error = CaptureError([&]() { UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("OnDamaged")); });
			TestFalse(TEXT("Re-remove raises"), Error.IsEmpty());
		});
	});

	// -------------------------------------------------------------------------
	// Function flags
	// -------------------------------------------------------------------------

	Describe(TEXT("GetFunctionFlags/SetFunctionFlags"), [this]()
	{
		It(TEXT("defaults are public, non-pure, with empty text fields"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			FBlueprintFunctionFlags Flags = UBlueprintToolset::GetFunctionFlags(Graph);
			TestEqual(TEXT("Public"), Flags.Access.Get(EBlueprintFunctionAccessSpecifier::Private), EBlueprintFunctionAccessSpecifier::Public);
			TestFalse(TEXT("Not pure"), Flags.bIsPure.Get(true));
			TestFalse(TEXT("Not const"), Flags.bIsConst.Get(true));
			TestEqual(TEXT("Empty category"), Flags.Category.Get(TEXT("x")), FString());
			TestEqual(TEXT("Empty tooltip"), Flags.Tooltip.Get(TEXT("x")), FString());
		});

		It(TEXT("every flag round-trips through set/get, one at a time"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			auto Check = [this, Blueprint](const FString& Name, TFunction<void(FBlueprintFunctionFlags&)> Set, TFunction<bool(const FBlueprintFunctionFlags&)> Verify)
			{
				UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Func_") + Name, {});
				FBlueprintFunctionFlags Flags;
				Set(Flags);
				UBlueprintToolset::SetFunctionFlags(Graph, Flags);
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				TestTrue(FString::Printf(TEXT("flag \"%s\" round-trips"), *Name), Verify(UBlueprintToolset::GetFunctionFlags(Graph)));
			};
			Check(TEXT("private"), [](FBlueprintFunctionFlags& F) { F.Access = EBlueprintFunctionAccessSpecifier::Private; },
				[](const FBlueprintFunctionFlags& F) { return F.Access == EBlueprintFunctionAccessSpecifier::Private; });
			Check(TEXT("protected"), [](FBlueprintFunctionFlags& F) { F.Access = EBlueprintFunctionAccessSpecifier::Protected; },
				[](const FBlueprintFunctionFlags& F) { return F.Access == EBlueprintFunctionAccessSpecifier::Protected; });
			Check(TEXT("pure"), [](FBlueprintFunctionFlags& F) { F.bIsPure = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsPure.Get(false); });
			Check(TEXT("const"), [](FBlueprintFunctionFlags& F) { F.bIsConst = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsConst.Get(false); });
			Check(TEXT("exec"), [](FBlueprintFunctionFlags& F) { F.bIsExec = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsExec.Get(false); });
			Check(TEXT("threadsafe"), [](FBlueprintFunctionFlags& F) { F.bIsThreadSafe = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsThreadSafe.Get(false); });
			Check(TEXT("callineditor"), [](FBlueprintFunctionFlags& F) { F.bIsCallInEditor = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsCallInEditor.Get(false); });
			Check(TEXT("unsafeconstruction"), [](FBlueprintFunctionFlags& F) { F.bIsUnsafeDuringActorConstruction = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsUnsafeDuringActorConstruction.Get(false); });
			Check(TEXT("deprecated"), [](FBlueprintFunctionFlags& F) { F.bIsDeprecated = true; }, [](const FBlueprintFunctionFlags& F) { return F.bIsDeprecated.Get(false); });
			Check(TEXT("category"), [](FBlueprintFunctionFlags& F) { F.Category = FString(TEXT("Corgi")); }, [](const FBlueprintFunctionFlags& F) { return F.Category.Get(FString()) == TEXT("Corgi"); });
			Check(TEXT("tooltip"), [](FBlueprintFunctionFlags& F) { F.Tooltip = FString(TEXT("Refreshes the contract row.")); }, [](const FBlueprintFunctionFlags& F) { return F.Tooltip.Get(FString()) == TEXT("Refreshes the contract row."); });
			Check(TEXT("keywords"), [](FBlueprintFunctionFlags& F) { F.Keywords = FString(TEXT("contract refresh")); }, [](const FBlueprintFunctionFlags& F) { return F.Keywords.Get(FString()) == TEXT("contract refresh"); });
			Check(TEXT("compacttitle"), [](FBlueprintFunctionFlags& F) { F.CompactNodeTitle = FString(TEXT("Refresh")); }, [](const FBlueprintFunctionFlags& F) { return F.CompactNodeTitle.Get(FString()) == TEXT("Refresh"); });
		});

		It(TEXT("a bool flag can be explicitly turned back off"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			FBlueprintFunctionFlags On; On.bIsPure = true;
			UBlueprintToolset::SetFunctionFlags(Graph, On);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("On"), UBlueprintToolset::GetFunctionFlags(Graph).bIsPure.Get(false));
			FBlueprintFunctionFlags Off; Off.bIsPure = false;
			UBlueprintToolset::SetFunctionFlags(Graph, Off);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestFalse(TEXT("Off"), UBlueprintToolset::GetFunctionFlags(Graph).bIsPure.Get(true));
		});

		It(TEXT("deprecation message round-trips alongside is_deprecated"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			FBlueprintFunctionFlags Flags;
			Flags.bIsDeprecated = true;
			Flags.DeprecationMessage = FString(TEXT("Use MyNewFunc instead."));
			UBlueprintToolset::SetFunctionFlags(Graph, Flags);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags Result = UBlueprintToolset::GetFunctionFlags(Graph);
			TestTrue(TEXT("Deprecated"), Result.bIsDeprecated.Get(false));
			TestEqual(TEXT("Message"), Result.DeprecationMessage.Get(FString()), FString(TEXT("Use MyNewFunc instead.")));
		});

		It(TEXT("partial sets preserve previously-set fields (flags and text)"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			FBlueprintFunctionFlags Flags;
			Flags.bIsPure = true;
			Flags.Access = EBlueprintFunctionAccessSpecifier::Private;
			Flags.Category = FString(TEXT("Corgi"));
			Flags.Tooltip = FString(TEXT("Refreshes the contract row."));
			UBlueprintToolset::SetFunctionFlags(Graph, Flags);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags ConstOnly; ConstOnly.bIsConst = true;
			UBlueprintToolset::SetFunctionFlags(Graph, ConstOnly);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags Result = UBlueprintToolset::GetFunctionFlags(Graph);
			TestTrue(TEXT("Const set"), Result.bIsConst.Get(false));
			TestTrue(TEXT("Pure preserved"), Result.bIsPure.Get(false));
			TestEqual(TEXT("Access preserved"), Result.Access.Get(EBlueprintFunctionAccessSpecifier::Public), EBlueprintFunctionAccessSpecifier::Private);
			TestEqual(TEXT("Category preserved"), Result.Category.Get(FString()), FString(TEXT("Corgi")));
			TestEqual(TEXT("Tooltip preserved"), Result.Tooltip.Get(FString()), FString(TEXT("Refreshes the contract row.")));
		});

		It(TEXT("empty strings clear category and text fields"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			FBlueprintFunctionFlags Populated;
			Populated.Category = FString(TEXT("Corgi"));
			Populated.Tooltip = FString(TEXT("t"));
			Populated.Keywords = FString(TEXT("k"));
			Populated.CompactNodeTitle = FString(TEXT("c"));
			UBlueprintToolset::SetFunctionFlags(Graph, Populated);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags Cleared;
			Cleared.Category = FString();
			Cleared.Tooltip = FString();
			Cleared.Keywords = FString();
			Cleared.CompactNodeTitle = FString();
			UBlueprintToolset::SetFunctionFlags(Graph, Cleared);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags Result = UBlueprintToolset::GetFunctionFlags(Graph);
			TestEqual(TEXT("Category cleared"), Result.Category.Get(TEXT("x")), FString());
			TestEqual(TEXT("Tooltip cleared"), Result.Tooltip.Get(TEXT("x")), FString());
			TestEqual(TEXT("Keywords cleared"), Result.Keywords.Get(TEXT("x")), FString());
			TestEqual(TEXT("CompactTitle cleared"), Result.CompactNodeTitle.Get(TEXT("x")), FString());
		});

		It(TEXT("a pure function's call node has no execution pins"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyPureFunc"), {});
			UBlueprintToolset::AddFunctionParam(Graph, TEXT("Result"), TEXT("int"), false, {});
			FBlueprintFunctionFlags Flags; Flags.bIsPure = true;
			UBlueprintToolset::SetFunctionFlags(Graph, Flags);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* EvtGraph = EventGraph(Blueprint);
			UEdGraphNode* CallNode = PlaceNode(EvtGraph, TEXT("self.MyPureFunc"), FIntPoint::ZeroValue);
			FBlueprintNodeInfo Info = NodeInfo(CallNode);
			TestTrue(TEXT("No execute pin"), FindPin(Info, TEXT("execute"), true).Name.IsEmpty());
			TestTrue(TEXT("No then pin"), FindPin(Info, TEXT("then"), false).Name.IsEmpty());
			TestFalse(TEXT("Has Result"), FindPin(Info, TEXT("Result"), false).Name.IsEmpty());
		});

		It(TEXT("AddFunctionGraph applies flags to the new function"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintFunctionFlags Flags;
			Flags.bIsPure = true;
			Flags.Access = EBlueprintFunctionAccessSpecifier::Private;
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyPureFunc"), Flags);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintFunctionFlags Result = UBlueprintToolset::GetFunctionFlags(Graph);
			TestTrue(TEXT("Pure"), Result.bIsPure.Get(false));
			TestEqual(TEXT("Private"), Result.Access.Get(EBlueprintFunctionAccessSpecifier::Public), EBlueprintFunctionAccessSpecifier::Private);
		});

		It(TEXT("rejects the event graph and dispatcher graphs"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* EvtGraph = EventGraph(Blueprint);
			FString Error = CaptureError([&]() { UBlueprintToolset::GetFunctionFlags(EvtGraph); });
			TestFalse(TEXT("Event graph raises"), Error.IsEmpty());
			UEdGraph* SigGraph = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged"));
			FBlueprintFunctionFlags Flags; Flags.bIsPure = true;
			Error = CaptureError([&]() { UBlueprintToolset::SetFunctionFlags(SigGraph, Flags); });
			TestFalse(TEXT("Dispatcher raises"), Error.IsEmpty());
		});
	});

	// -------------------------------------------------------------------------
	// Node references
	// -------------------------------------------------------------------------

	Describe(TEXT("CreateNode and GetNodeTypePins take references"), [this]()
	{
		It(TEXT("CreateNode creates the node a reference names, and GetNodeInfos reads the reference back"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			if (!TestNotNull(TEXT("Created"), Node))
			{
				return;
			}
			TestTrue(TEXT("A function call"), Node->IsA<UK2Node_CallFunction>());
			const FBlueprintNodeInfo Info = NodeInfo(Node);
			TestEqual(TEXT("Reference"), Info.Reference, FString(TEXT("KismetSystemLibrary.PrintString")));
			TestEqual(TEXT("No anchor name"), Info.AnchorName, FString());
			TestEqual(TEXT("Position"), Info.Position, FIntPoint(1, 2));
		});

		It(TEXT("CreateNode refuses a palette id, listing the matching references, and creates nothing"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const int32 NodesBefore = Graph->Nodes.Num();
			const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("Development|PrintString"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Refuses palette ids"), Error.Contains(TEXT("Palette type ids are not accepted")));
			TestTrue(TEXT("Lists the matching reference"), Error.Contains(TEXT("KismetSystemLibrary.PrintString")));
			TestEqual(TEXT("Creates nothing"), Graph->Nodes.Num(), NodesBefore);
			const FString Padded = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("  Development|PrintString  "), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Surrounding spaces still get the matching references"), Padded.Contains(TEXT("KismetSystemLibrary.PrintString")));
		});

		It(TEXT("CreateNode refuses a palette id that matches nothing, pointing at FindNodeReferences"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("NoSuchCategory|NoSuchNode"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Says nothing matches"), Error.Contains(TEXT("No reference matches the palette id")));
			TestTrue(TEXT("Points at FindNodeReferences"), Error.Contains(TEXT("FindNodeReferences")));
		});

		It(TEXT("CreateNode refuses the toolset-only palette prefixes, naming what to use instead"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("AddEvent|Custom|Foo"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("AddEvent| names AddEvent"), Error.Contains(TEXT("AddEvent")) && Error.Contains(TEXT("not accepted")));
			TestTrue(TEXT("AddEvent|Custom| says what to pass to AddEvent"), Error.Contains(TEXT("\"Custom|Foo\"")));
			Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("AddEvent|ReceiveBeginPlay"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("AddEvent|<Name> says to pass the event's name or its entry reference"), Error.Contains(TEXT("FindNodeReferences")) && Error.Contains(TEXT("ReceiveBeginPlay")));

			Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("Variables|Default|GetHealth"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Variables| getter names its reference"), Error.Contains(TEXT("\"self.Health\"")));
			Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("Variables|SetHealth"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Variables| setter names its reference"), Error.Contains(TEXT("\"set self.Health\"")));

			Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("Default|EventDispatcherOnDamaged"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("A dispatcher event names AddEvent"), Error.Contains(TEXT("AddEvent")) && Error.Contains(TEXT("not accepted")));
			TestTrue(TEXT("A dispatcher event points at the entry reference FindNodeReferences returns"), Error.Contains(TEXT("FindNodeReferences")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			Error = CaptureError([&]() { UBlueprintToolset::CreateNode(FuncGraph, TEXT("|CallParentFunction"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("|CallParentFunction names the parent reference"), Error.Contains(TEXT("\"parent.MyFunc\"")));
		});

		It(TEXT("CreateNode sends entry points to AddEvent and says it cannot create timelines or add-component nodes"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			for (const TCHAR* EntryReference : { TEXT("entry self.ReceiveBeginPlay"), TEXT("entry Custom|Foo"), TEXT("Custom|Foo"), TEXT("Key|F5") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, EntryReference, FIntPoint::ZeroValue); });
				TestTrue(FString::Printf(TEXT("%s names AddEvent"), EntryReference), Error.Contains(TEXT("AddEvent")));
				TestFalse(FString::Printf(TEXT("%s does not name the library function"), EntryReference), Error.Contains(TEXT("CreateEntryPoint")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), EntryReference), Error.Contains(TEXT("palette id")));
			}
			for (const TCHAR* TimelineReference : { TEXT("|Timeline"), TEXT("Timeline|Fade") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TimelineReference, FIntPoint::ZeroValue); });
				TestTrue(FString::Printf(TEXT("%s cannot be created"), TimelineReference), Error.Contains(TEXT("which no DSL statement creates")));
				TestTrue(FString::Printf(TEXT("%s names the AddTimeline tool"), TimelineReference), Error.Contains(TEXT("AddTimeline creates a timeline")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), TimelineReference), Error.Contains(TEXT("palette id")));
				TestFalse(FString::Printf(TEXT("%s sends no agent to Python"), TimelineReference), Error.Contains(TEXT("unreal.BlueprintEditorLibrary.add_timeline")));
			}
			for (const TCHAR* ComponentReference : { TEXT("|AddComponent"), TEXT("AddComponent|Mesh") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, ComponentReference, FIntPoint::ZeroValue); });
				TestTrue(FString::Printf(TEXT("%s cannot be created"), ComponentReference), Error.Contains(TEXT("which no DSL statement creates")));
				TestTrue(FString::Printf(TEXT("%s names the script function"), ComponentReference), Error.Contains(TEXT("unreal.BlueprintEditorLibrary.add_component_node")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), ComponentReference), Error.Contains(TEXT("palette id")));
			}
		});

		It(TEXT("CreateNode creates a family reference shaped like a palette id"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("InstancedStruct|MakeInstancedStruct"), FIntPoint::ZeroValue);
			if (TestNotNull(TEXT("Created"), Node))
			{
				TestEqual(TEXT("Reads back"), NodeInfo(Node).Reference, FString(TEXT("InstancedStruct|MakeInstancedStruct")));
			}
		});

		It(TEXT("GetNodeTypePins refuses a palette id that matches nothing, pointing at FindNodeReferences"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			const FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("NoSuchCategory|NoSuchNode")); });
			TestTrue(TEXT("Says nothing matches"), Error.Contains(TEXT("No reference matches the palette id")));
			TestTrue(TEXT("Points at FindNodeReferences"), Error.Contains(TEXT("FindNodeReferences")));
		});

		It(TEXT("GetNodeTypePins leaves no undo entry"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			GEditor->ResetTransaction(FText::FromString(TEXT("BlueprintToolsetProbeUndoTest")));
			const int32 QueueBefore = GEditor->Trans->GetQueueLength();
			const FBlueprintNodeInfo Info = UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.PrintString"));
			TestFalse(TEXT("the probe reports the node's pins"), Info.InputPins.IsEmpty());
			TestEqual(TEXT("the probe leaves the undo buffer as it was"), GEditor->Trans->GetQueueLength(), QueueBefore);
			GEditor->ResetTransaction(FText::FromString(TEXT("BlueprintToolsetProbeUndoTest")));
		});

		It(TEXT("GetNodeTypePins refuses the toolset-only palette prefixes, naming what to use instead"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("AddEvent|Custom|Foo")); });
			TestTrue(TEXT("AddEvent| names AddEvent"), Error.Contains(TEXT("AddEvent")) && Error.Contains(TEXT("not accepted")));
			TestTrue(TEXT("AddEvent|Custom| says what to pass to AddEvent"), Error.Contains(TEXT("\"Custom|Foo\"")));
			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("AddEvent|ReceiveBeginPlay")); });
			TestTrue(TEXT("AddEvent|<Name> says to pass the event's name or its entry reference"), Error.Contains(TEXT("FindNodeReferences")) && Error.Contains(TEXT("ReceiveBeginPlay")));

			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("Variables|Default|GetHealth")); });
			TestTrue(TEXT("Variables| getter names its reference"), Error.Contains(TEXT("\"self.Health\"")));
			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("Variables|SetHealth")); });
			TestTrue(TEXT("Variables| setter names its reference"), Error.Contains(TEXT("\"set self.Health\"")));

			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("Default|EventDispatcherOnDamaged")); });
			TestTrue(TEXT("A dispatcher event names AddEvent"), Error.Contains(TEXT("AddEvent")) && Error.Contains(TEXT("not accepted")));
			TestTrue(TEXT("A dispatcher event points at the entry reference FindNodeReferences returns"), Error.Contains(TEXT("FindNodeReferences")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunc"), {});
			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(FuncGraph, TEXT("|CallParentFunction")); });
			TestTrue(TEXT("|CallParentFunction names the parent reference"), Error.Contains(TEXT("\"parent.MyFunc\"")));
		});

		It(TEXT("GetNodeTypePins sends entry points to AddEvent and refuses timelines and add-component nodes as declarations"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			for (const TCHAR* EntryReference : { TEXT("entry self.ReceiveBeginPlay"), TEXT("entry Custom|Foo"), TEXT("Custom|Foo"), TEXT("Key|F5") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, EntryReference); });
				TestTrue(FString::Printf(TEXT("%s names AddEvent"), EntryReference), Error.Contains(TEXT("AddEvent")));
				TestFalse(FString::Printf(TEXT("%s does not name the library function"), EntryReference), Error.Contains(TEXT("CreateEntryPoint")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), EntryReference), Error.Contains(TEXT("palette id")));
			}
			for (const TCHAR* TimelineReference : { TEXT("|Timeline"), TEXT("Timeline|Fade") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TimelineReference); });
				TestTrue(FString::Printf(TEXT("%s cannot be created"), TimelineReference), Error.Contains(TEXT("which no DSL statement creates")));
				TestTrue(FString::Printf(TEXT("%s names the AddTimeline tool"), TimelineReference), Error.Contains(TEXT("AddTimeline creates a timeline")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), TimelineReference), Error.Contains(TEXT("palette id")));
				TestFalse(FString::Printf(TEXT("%s sends no agent to Python"), TimelineReference), Error.Contains(TEXT("unreal.BlueprintEditorLibrary.add_timeline")));
			}
			for (const TCHAR* ComponentReference : { TEXT("|AddComponent"), TEXT("AddComponent|Mesh") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, ComponentReference); });
				TestTrue(FString::Printf(TEXT("%s cannot be created"), ComponentReference), Error.Contains(TEXT("which no DSL statement creates")));
				TestTrue(FString::Printf(TEXT("%s names the script function"), ComponentReference), Error.Contains(TEXT("unreal.BlueprintEditorLibrary.add_component_node")));
				TestFalse(FString::Printf(TEXT("%s is not described as a palette id"), ComponentReference), Error.Contains(TEXT("palette id")));
			}
		});

		It(TEXT("AddEvent and GetNodeTypePins refusals name the DSL form, not a removed tool"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			for (const TCHAR* NodeReference : { TEXT("|ExecutionSequence"), TEXT("set self.Health"), TEXT("KismetSystemLibrary.PrintString") })
			{
				const FString Error = CaptureError([Blueprint, NodeReference]() { UBlueprintToolset::AddEvent(Blueprint, NodeReference, {}); });
				AddInfo(FString::Printf(TEXT("AddEvent(%s): %s"), NodeReference, *Error));
				TestFalse(FString::Printf(TEXT("AddEvent(%s) raises"), NodeReference), Error.IsEmpty());
				TestFalse(FString::Printf(TEXT("AddEvent(%s) names no removed tool"), NodeReference), Error.Contains(TEXT("CreateNode")));
				TestFalse(FString::Printf(TEXT("AddEvent(%s) names no palette-id function"), NodeReference), Error.Contains(TEXT("find_node_types")));
			}
			for (const TCHAR* NodeReference : { TEXT("|ExecutionSequence"), TEXT("KismetSystemLibrary.PrintString") })
			{
				const FString Error = CaptureError([Blueprint, NodeReference]() { UBlueprintToolset::AddEvent(Blueprint, NodeReference, {}); });
				TestTrue(FString::Printf(TEXT("AddEvent(%s) points at the DSL's Write and Edit"), NodeReference),
					Error.Contains(TEXT("BlueprintDslToolset")) && Error.Contains(TEXT("Write")) && Error.Contains(TEXT("Edit")));
			}
			for (const TCHAR* Declaration : { TEXT("Timeline|Fade"), TEXT("AddComponent|Mesh") })
			{
				const FString Error = CaptureError([Graph, Declaration]() { UBlueprintToolset::GetNodeTypePins(Graph, Declaration); });
				AddInfo(FString::Printf(TEXT("GetNodeTypePins(%s): %s"), Declaration, *Error));
				TestTrue(FString::Printf(TEXT("GetNodeTypePins(%s) says it is a declaration"), Declaration), Error.Contains(TEXT("is a declaration")));
				TestFalse(FString::Printf(TEXT("GetNodeTypePins(%s) names no removed tool"), Declaration), Error.Contains(TEXT("CreateNode")));
			}
		});

		It(TEXT("AddTimeline adds a timeline node to an event graph and refuses a taken name or a function graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Timeline = UBlueprintToolset::AddTimeline(Blueprint, Graph, TEXT("FadeTimeline"));
			if (TestNotNull(TEXT("Timeline added"), Timeline))
			{
				TestTrue(TEXT("The node is in the event graph"), Graph->Nodes.Contains(Timeline));
				TestNotNull(TEXT("The Blueprint holds the timeline"), Blueprint->FindTimelineTemplateByVariableName(TEXT("FadeTimeline")));
				TestEqual(TEXT("The node reads as the timeline's anchor"), NodeInfo(Timeline).AnchorName, FString(TEXT("FadeTimeline")));
			}
			const FString Taken = CaptureError([Blueprint, Graph]() { UBlueprintToolset::AddTimeline(Blueprint, Graph, TEXT("FadeTimeline")); });
			TestTrue(TEXT("A taken name is refused by name"), Taken.Contains(TEXT("\"FadeTimeline\" already exists")));
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TimelineHost"), {});
			const FString InFunction = CaptureError([Blueprint, Function]() { UBlueprintToolset::AddTimeline(Blueprint, Function, TEXT("Other")); });
			TestTrue(TEXT("A function graph is refused"), InFunction.Contains(TEXT("only in event graphs")));
			UBlueprint* Other = CreateActorBlueprint(TEXT("Other"));
			const FString Foreign = CaptureError([Other, Graph]() { UBlueprintToolset::AddTimeline(Other, Graph, TEXT("Other")); });
			TestTrue(TEXT("A graph of another Blueprint is refused"), Foreign.Contains(TEXT("is not a graph of")));
		});

		It(TEXT("AddTimeline refuses a Blueprint without a generated class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const TSubclassOf<UObject> GeneratedClass = Blueprint->GeneratedClass;
			Blueprint->GeneratedClass = nullptr;
			const FString Error = CaptureError([Blueprint, Graph]() { UBlueprintToolset::AddTimeline(Blueprint, Graph, TEXT("FadeTimeline")); });
			const bool bAdded = Blueprint->FindTimelineTemplateByVariableName(TEXT("FadeTimeline")) != nullptr;
			Blueprint->GeneratedClass = GeneratedClass;
			TestTrue(FString::Printf(TEXT("The refusal names the missing class and the compile step: %s"), *Error),
				Error.Contains(TEXT("no generated class")) && Error.Contains(TEXT("CompileBlueprint")));
			TestFalse(TEXT("No timeline is added"), bAdded);
		});

		It(TEXT("GetNodeInfos reads a timeline's reference and anchor name"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			UEdGraphNode* Timeline = UBlueprintEditorLibrary::AddTimeline(Graph, TEXT("FadeTimeline"), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("Timeline added"), Timeline))
			{
				const FBlueprintNodeInfo Info = NodeInfo(Timeline);
				TestEqual(TEXT("Reference"), Info.Reference, FString(TEXT("|Timeline")));
				TestEqual(TEXT("Anchor name"), Info.AnchorName, FString(TEXT("FadeTimeline")));
			}
		});

		It(TEXT("CreateNode surfaces the library's error for an unresolved reference"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.NoSuchFunction"), FIntPoint::ZeroValue); });
			TestTrue(TEXT("Names the reference"), Error.Contains(TEXT("NoSuchFunction")));
			TestFalse(TEXT("Not a palette refusal"), Error.Contains(TEXT("Palette type ids")));
		});

		It(TEXT("a reference found from palette text creates through CreateNode"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, TEXT("Development|PrintString"));
			if (!TestTrue(TEXT("Has a match"), Matches.Num() >= 1))
			{
				return;
			}
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, Matches[0].Reference, FIntPoint::ZeroValue);
			if (TestNotNull(TEXT("Created"), Node))
			{
				TestEqual(TEXT("Reads back as the match"), NodeInfo(Node).Reference, Matches[0].Reference);
			}
		});

		It(TEXT("GetNodeTypePins returns a reference's pins without changing the Blueprint, and refuses palette ids"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const int32 NodesBefore = Graph->Nodes.Num();
			Blueprint->GetOutermost()->SetDirtyFlag(false);
			const FBlueprintNodeInfo Info = UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.PrintString"));
			TestFalse(TEXT("Has InString"), FindPin(Info, TEXT("InString"), true).Name.IsEmpty());
			TestFalse(TEXT("Has then"), FindPin(Info, TEXT("then"), false).Name.IsEmpty());
			TestEqual(TEXT("Reference"), Info.Reference, FString(TEXT("KismetSystemLibrary.PrintString")));
			TestEqual(TEXT("No node left behind"), Graph->Nodes.Num(), NodesBefore);
			TestFalse(TEXT("Does not dirty the package"), Blueprint->GetOutermost()->IsDirty());

			FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("Development|PrintString")); });
			TestTrue(TEXT("Refuses a palette id with its references"), Error.Contains(TEXT("KismetSystemLibrary.PrintString")));
			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("entry self.ReceiveBeginPlay")); });
			TestTrue(TEXT("Sends an entry point to AddEvent"), Error.Contains(TEXT("AddEvent")));
			Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.NoSuchFunction")); });
			TestFalse(TEXT("Raises for an unresolved reference"), Error.IsEmpty());
			TestEqual(TEXT("Still no node left behind"), Graph->Nodes.Num(), NodesBefore);
			TestFalse(TEXT("Still not dirty"), Blueprint->GetOutermost()->IsDirty());
		});

		It(TEXT("FindNodeReferences finds references by palette text, narrowed by context pins"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			auto HasPrintString = [](const TArray<FBlueprintNodeReferenceMatch>& Matches)
			{
				return Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("KismetSystemLibrary.PrintString"); });
			};
			const TArray<FBlueprintNodeReferenceMatch> ByText = UBlueprintToolset::FindNodeReferences(Graph, TEXT("print string"), {});
			TestTrue(TEXT("Finds PrintString by its menu text"), HasPrintString(ByText));

			UEdGraphNode* ToLower = PlaceNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint::ZeroValue);
			const TArray<FBlueprintPinID> ContextPins { NodeInfo(ToLower).OutputPins[0].PinId };
			const TArray<FBlueprintNodeReferenceMatch> Unfiltered = UBlueprintToolset::FindNodeReferences(Graph, TEXT("string"), {});
			const TArray<FBlueprintNodeReferenceMatch> FromPins = UBlueprintToolset::FindNodeReferences(Graph, TEXT("string"), ContextPins);
			TestTrue(TEXT("A string output still finds PrintString"), HasPrintString(FromPins));
			TestTrue(TEXT("Context pins narrow the matches"), FromPins.Num() > 0 && FromPins.Num() < Unfiltered.Num());

			FBlueprintPinID BadPin = ContextPins[0];
			BadPin.IndexId = 99;
			const FString Error = CaptureError([&]() { UBlueprintToolset::FindNodeReferences(Graph, TEXT("string"), TArray<FBlueprintPinID>{ BadPin }); });
			TestTrue(TEXT("A bad context pin raises"), Error.Contains(TEXT("index 99")));

			UEdGraph* OtherGraph = EventGraph(CreateActorBlueprint());
			const FString ForeignError = CaptureError([&]() { UBlueprintToolset::FindNodeReferences(OtherGraph, TEXT("string"), ContextPins); });
			TestTrue(TEXT("A context pin on a node outside the graph names both graphs"),
				ForeignError.Contains(Graph->GetName()) && ForeignError.Contains(TEXT("not in graph")) && ForeignError.Contains(ToLower->GetName()));
		});

		It(TEXT("FindNodeReferences refuses a query with nothing to match"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			for (const TCHAR* Query : { TEXT(""), TEXT("   ") })
			{
				const FString Error = CaptureError([&]() { UBlueprintToolset::FindNodeReferences(Graph, Query, {}); });
				TestTrue(FString::Printf(TEXT("\"%s\" raises an error naming the query"), Query), Error.Contains(TEXT("Query")));
			}
		});

		It(TEXT("FindReferencesForPaletteEntry maps palette text and old palette ids to references"), [this]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			for (const TCHAR* MenuText : { TEXT("Development|PrintString"), TEXT("Print String") })
			{
				const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintToolset::FindReferencesForPaletteEntry(Graph, MenuText);
				TestTrue(FString::Printf(TEXT("'%s' finds PrintString"), MenuText), Matches.ContainsByPredicate(
					[](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("KismetSystemLibrary.PrintString"); }));
			}
			TestFalse(TEXT("A null graph raises"), CaptureError([]() { UBlueprintToolset::FindReferencesForPaletteEntry(nullptr, TEXT("Print String")); }).IsEmpty());
		});

		It(TEXT("the node lookups take references, and the palette-id functions are gone"), [this]()
		{
			for (const TCHAR* AgentTool : { TEXT("CreateNode"), TEXT("GetNodeTypePins"), TEXT("GetNodeInfos"), TEXT("FindNodeReferences"), TEXT("FindReferencesForPaletteEntry") })
			{
				const UFunction* Function = UBlueprintToolset::StaticClass()->FindFunctionByName(AgentTool);
				TestTrue(FString::Printf(TEXT("%s is AICallable"), AgentTool), Function && Function->HasMetaData(TEXT("AICallable")));
			}
			for (const TCHAR* Removed : { TEXT("CreateNodeByPaletteId"), TEXT("GetNodeTypePinsByPaletteId"), TEXT("GetNodeTypeId"), TEXT("FindNodeTypes"), TEXT("FindNodeCategories") })
			{
				TestNull(FString::Printf(TEXT("%s is gone"), Removed), UBlueprintToolset::StaticClass()->FindFunctionByName(Removed));
			}
		});
	});

	// -------------------------------------------------------------------------
	// Node queries
	// -------------------------------------------------------------------------

	Describe(TEXT("Node creation, queries, pins"), [this]()
	{
		It(TEXT("adds and finds a node by reference, reading back its NodeInfo"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Added = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			TestNotNull(TEXT("Created"), Added);
			TestTrue(TEXT("Findable"), UBlueprintToolset::FindNodes(Graph).Contains(Added));
			FBlueprintNodeInfo Info = NodeInfo(Added);
			TestEqual(TEXT("Node matches"), Info.Node.Get(), Added);
			TestEqual(TEXT("Position"), Info.Position, FIntPoint(1, 2));
			TestEqual(TEXT("Reference"), Info.Reference, FString(TEXT("KismetSystemLibrary.PrintString")));
		});

		// D-33: the node info a tool returns describes the node as its tooltip does.
		It(TEXT("NodeDescriptionInInfo"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Added = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(0, 0));
			if (!TestNotNull(TEXT("Created"), Added))
			{
				return;
			}
			const FBlueprintNodeInfo Info = NodeInfo(Added);
			// Read through reflection, as a tool result is serialized.
			const FStrProperty* Description = FindFProperty<FStrProperty>(FBlueprintNodeInfo::StaticStruct(), TEXT("Description"));
			if (!TestNotNull(TEXT("FBlueprintNodeInfo has a Description"), Description))
			{
				return;
			}
			const FString Text = Description->GetPropertyValue_InContainer(&Info);
			TestFalse(TEXT("Description is not empty"), Text.IsEmpty());
			TestEqual(TEXT("Description is the node's tooltip"), Text, Added->GetTooltipText().ToString());
		});

		It(TEXT("deletes a node"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Added = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			UBlueprintToolset::DeleteNode(Added);
			TestFalse(TEXT("Gone"), UBlueprintToolset::FindNodes(Graph).Contains(Added));
		});

		It(TEXT("creates a macro node by reference and reads it back"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = PlaceNode(Graph, TEXT("/Engine/EditorBlueprintResources/StandardMacros.ForLoop"), FIntPoint(100, 100));
			TestNotNull(TEXT("Created"), Node);
			TestTrue(TEXT("Findable"), UBlueprintToolset::FindNodes(Graph).Contains(Node));
			TestEqual(TEXT("Reference"), NodeInfo(Node).Reference, FString(TEXT("/Engine/EditorBlueprintResources/StandardMacros.ForLoop")));
		});

		It(TEXT("find_nodes filters by title, class, both, or neither; entry_points_only"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			TArray<UEdGraphNode*> ByTitle = UBlueprintToolset::FindNodes(Graph, FString(TEXT("print")), nullptr, false);
			TestTrue(TEXT("Found by title"), ByTitle.Num() > 0);

			TArray<UEdGraphNode*> ByClass = UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_Event::StaticClass(), false);
			TestTrue(TEXT("Found events"), ByClass.Num() > 0);
			for (UEdGraphNode* N : ByClass) { TestTrue(TEXT("Is event"), N->IsA<UK2Node_Event>()); }

			TArray<UEdGraphNode*> NoMatch = UBlueprintToolset::FindNodes(Graph, FString(TEXT("zzznomatch")), nullptr, false);
			TestEqual(TEXT("Empty"), NoMatch.Num(), 0);

			TArray<UEdGraphNode*> EntryPoints = UBlueprintToolset::FindNodes(Graph, FString(), nullptr, true);
			TestTrue(TEXT("Has entry points"), EntryPoints.Num() > 0);
			for (UEdGraphNode* N : EntryPoints) { TestTrue(TEXT("Is event"), N->IsA<UK2Node_Event>()); }

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			TArray<UEdGraphNode*> FuncEntries = UBlueprintToolset::FindNodes(FuncGraph, FString(), nullptr, true);
			TestEqual(TEXT("Single entry"), FuncEntries.Num(), 1);
			TestTrue(TEXT("Is FunctionEntry"), FuncEntries[0]->IsA<UK2Node_FunctionEntry>());
		});

		It(TEXT("get_connected_subgraph returns only reachable nodes"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			TArray<UEdGraphNode*> Events = UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_Event::StaticClass(), false);
			if (!TestTrue(TEXT("At least 2 events"), Events.Num() >= 2)) { return; }
			UEdGraphNode* FirstEvent = Events[0];
			UEdGraphNode* SecondEvent = Events[1];
			UEdGraphNode* PrintNode = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(300, 0));
			Connect(
				FindPin(NodeInfo(FirstEvent), TEXT("then"), false).PinId,
				FindPin(NodeInfo(PrintNode), TEXT("execute"), true).PinId);
			TArray<FBlueprintNodeInfo> FirstSub = UBlueprintToolset::GetConnectedSubgraph(FirstEvent);
			bool bHasFirst = false, bHasPrint = false;
			for (const FBlueprintNodeInfo& I : FirstSub) { bHasFirst |= (I.Node == FirstEvent); bHasPrint |= (I.Node == PrintNode); }
			TestTrue(TEXT("First subgraph has event"), bHasFirst);
			TestTrue(TEXT("First subgraph has print"), bHasPrint);
			TArray<FBlueprintNodeInfo> SecondSub = UBlueprintToolset::GetConnectedSubgraph(SecondEvent);
			bool bSecondHasPrint = false;
			for (const FBlueprintNodeInfo& I : SecondSub) { bSecondHasPrint |= (I.Node == PrintNode); }
			TestFalse(TEXT("Second subgraph does not have print"), bSecondHasPrint);

			UEdGraphNode* Isolated = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			TArray<FBlueprintNodeInfo> IsolatedSub = UBlueprintToolset::GetConnectedSubgraph(Isolated);
			TestEqual(TEXT("Just itself"), IsolatedSub.Num(), 1);
		});

		It(TEXT("get_node_type_pins returns pins for a known type and raises for an unknown one, without dirtying"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			Blueprint->GetOutermost()->SetDirtyFlag(false);
			FBlueprintNodeInfo Info = UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.PrintString"));
			TestFalse(TEXT("Has InString"), FindPin(Info, TEXT("InString"), true).Name.IsEmpty());
			TestFalse(TEXT("Has then"), FindPin(Info, TEXT("then"), false).Name.IsEmpty());
			const FString Error = CaptureError([&]() { UBlueprintToolset::GetNodeTypePins(Graph, TEXT("KismetSystemLibrary.NoSuchNode")); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
			TestFalse(TEXT("Does not dirty the package"), Blueprint->GetOutermost()->IsDirty());
		});

		It(TEXT("get_node_infos returns one NodeInfo per supplied node"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			TArray<UEdGraphNode*> Nodes = UBlueprintToolset::FindNodes(Graph);
			TArray<FBlueprintNodeInfo> Infos = UBlueprintToolset::GetNodeInfos(Nodes);
			TestEqual(TEXT("Same count"), Infos.Num(), Nodes.Num());
			for (const FBlueprintNodeInfo& I : Infos) { TestTrue(TEXT("Node in list"), Nodes.Contains(I.Node)); }
		});

		It(TEXT("SetNodePosition moves a node"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			UBlueprintToolset::SetNodePosition(Node, FIntPoint(100, 200));
			TestEqual(TEXT("Moved"), NodeInfo(Node).Position, FIntPoint(100, 200));
		});

		It(TEXT("add/remove node pin round-trips the new pin's index"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("|ExecutionSequence"), FIntPoint::ZeroValue);
			const int32 BeforeCount = NodeInfo(Node).OutputPins.Num();
			FBlueprintPinID NewPin = UBlueprintToolset::AddNodePin(Node);
			const TArray<FBlueprintPinInfo>& AfterPins = NodeInfo(Node).OutputPins;
			TestEqual(TEXT("One more pin"), AfterPins.Num(), BeforeCount + 1);
			UBlueprintToolset::RemoveNodePin(Node, NewPin);
			TestEqual(TEXT("Back to original count"), NodeInfo(Node).OutputPins.Num(), BeforeCount);
		});

		It(TEXT("retarget_node_class updates a node's class reference and marks the package dirty"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* CastNode = UBlueprintToolset::CreateNode(Graph, TEXT("cast Actor"), FIntPoint::ZeroValue);
			UBlueprintToolset::RetargetNodeClass(CastNode, AActor::StaticClass(), APawn::StaticClass());
			TestEqual(TEXT("Reference names Pawn"), NodeInfo(CastNode).Reference, FString(TEXT("cast Pawn")));
		});

		It(TEXT("retarget_node_class raises for unsupported node types or a mismatched old_class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* MacroNode = UBlueprintToolset::CreateNode(Graph, TEXT("/Engine/EditorBlueprintResources/StandardMacros.ForLoop"), FIntPoint::ZeroValue);
			FString Error = CaptureError([&]() { UBlueprintToolset::RetargetNodeClass(MacroNode, AActor::StaticClass(), APawn::StaticClass()); });
			TestFalse(TEXT("Unsupported raises"), Error.IsEmpty());
			UEdGraphNode* CastNode = UBlueprintToolset::CreateNode(Graph, TEXT("cast Actor"), FIntPoint::ZeroValue);
			Error = CaptureError([&]() { UBlueprintToolset::RetargetNodeClass(CastNode, APawn::StaticClass(), ACharacter::StaticClass()); });
			TestFalse(TEXT("Wrong old_class raises"), Error.IsEmpty());
		});

		It(TEXT("create_node with a parent reference adds a call node to an override graph, raising with no parent"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("Parent"));
			UEdGraph* ParentFunc = UBlueprintToolset::AddFunctionGraph(Parent, TEXT("MyFunc"), {});
			UBlueprintToolset::AddFunctionParam(ParentFunc, TEXT("Out"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateActorBlueprint(TEXT("Child"));
			UBlueprintToolset::SetParent(Child, Parent->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Child, false);
			UEdGraph* Override = UBlueprintToolset::AddFunctionGraph(Child, TEXT("MyFunc"), {});
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Override, TEXT("parent.MyFunc"), FIntPoint(300, 0));
			TestTrue(TEXT("Is CallParentFunction"), Node && Node->IsA<UK2Node_CallParentFunction>());
			TestEqual(TEXT("Reference round-trips"), NodeInfo(Node).Reference, FString(TEXT("parent.MyFunc")));
			UBlueprintToolset::CompileBlueprint(Child, false);

			UEdGraph* NoParentGraph = UBlueprintToolset::AddFunctionGraph(Child, TEXT("BrandNewFunc"), {});
			const FString Error = CaptureError([&]() { UBlueprintToolset::CreateNode(NoParentGraph, TEXT("parent.BrandNewFunc"), FIntPoint(300, 0)); });
			TestFalse(TEXT("Raises with no parent"), Error.IsEmpty());
		});
	});

	// -------------------------------------------------------------------------
	// Pins
	// -------------------------------------------------------------------------

	Describe(TEXT("Pins: connect/disconnect/get/set value"), [this]()
	{
		It(TEXT("gets and sets a pin's value, dirtying the package"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			const FBlueprintPinID Pin = NodeInfo(Node).InputPins[1].PinId;
			UBlueprintToolset::SetPinValue(Pin, TEXT("Hi there!"));
			TestEqual(TEXT("Value round-trips"), UBlueprintToolset::GetPinValue(Pin), FString(TEXT("Hi there!")));
		});

		It(TEXT("setting an exec pin's value raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1, 2));
			const FBlueprintPinID ExecPin = NodeInfo(Node).InputPins[0].PinId;
			const FString Error = CaptureError([&]() { UBlueprintToolset::SetPinValue(ExecPin, TEXT("invalid")); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("connects and then disconnects two pins"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* PrintNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
			UEdGraphNode* ToLowerNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint(100, 200));
			const FBlueprintPinID PrintPin = NodeInfo(PrintNode).InputPins[1].PinId;
			const FBlueprintPinID ToLowerPin = NodeInfo(ToLowerNode).OutputPins[0].PinId;
			UBlueprintToolset::ConnectPins(ToLowerPin, PrintPin);
			TestTrue(TEXT("Connected"), NodeInfo(ToLowerNode).OutputPins[0].ConnectedPins.Num() > 0);
			UBlueprintToolset::DisconnectPins(ToLowerPin, PrintPin);
			TestEqual(TEXT("Disconnected"), NodeInfo(ToLowerNode).OutputPins[0].ConnectedPins.Num(), 0);
		});

		It(TEXT("connecting an object to an input of one of its subclasses raises with a cast hint"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("MyPawn"),
				FEdGraphPinType(UEdGraphSchema_K2::PC_Object, NAME_None, APawn::StaticClass(), EPinContainerType::None, false, FEdGraphTerminalType()));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* SetNode = UBlueprintToolset::CreateNode(Graph, TEXT("set self.MyPawn"), FIntPoint(200, 0));
			UEdGraphNode* OwnerNode = UBlueprintToolset::CreateNode(Graph, TEXT("self.GetOwner"), FIntPoint::ZeroValue);
			const FString Error = CaptureError([this, OwnerNode, SetNode]()
			{
				UBlueprintToolset::ConnectPins(FindPin(NodeInfo(OwnerNode), TEXT("ReturnValue"), false).PinId, FindPin(NodeInfo(SetNode), TEXT("MyPawn"), true).PinId);
			});
			TestTrue(FString::Printf(TEXT("names the cast reference (got: %s)"), *Error), Error.Contains(TEXT("\"cast Pawn\"")));
			TestFalse(FString::Printf(TEXT("leaves out the pin lists (got: %s)"), *Error), Error.Contains(TEXT("Pins on")));
		});

		It(TEXT("connecting exec to data raises, blaming exec/data and listing only the requested side"), [this]()
		{
			// The blame is the schema's English message text.
			BlueprintDslTest::FScopedEnglishMessages English;
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* PrintNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
			UEdGraphNode* ToLowerNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint(100, 200));
			const FBlueprintPinID ExecOut = NodeInfo(PrintNode).OutputPins[0].PinId;
			const FBlueprintPinID StringIn = NodeInfo(ToLowerNode).InputPins[0].PinId;
			const FString Message = CaptureError([&]() { UBlueprintToolset::ConnectPins(ExecOut, StringIn); });
			TestTrue(TEXT("Blames execution"), Message.ToLower().Contains(TEXT("execution")));
			TestTrue(TEXT("Restates output index"), Message.Contains(FString::Printf(TEXT("output[%d]"), ExecOut.IndexId)));
			TestTrue(TEXT("Restates input index"), Message.Contains(FString::Printf(TEXT("input[%d]"), StringIn.IndexId)));
			TestTrue(TEXT("Lists pins"), Message.Contains(TEXT("Pins on")));
			TestFalse(TEXT("Omits the non-requested side"), Message.Contains(TEXT("InString")));
		});

		It(TEXT("disconnecting an absent connection raises, restating both pins and listing existing connections"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* PrintNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
			UEdGraphNode* ToLowerNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint(100, 200));
			const FBlueprintPinID PrintPin = NodeInfo(PrintNode).InputPins[1].PinId;
			const FBlueprintPinID ToLowerPin = NodeInfo(ToLowerNode).OutputPins[0].PinId;
			FString Message = CaptureError([&]() { UBlueprintToolset::DisconnectPins(ToLowerPin, PrintPin); });
			TestTrue(TEXT("Not connected"), Message.Contains(TEXT("are not connected")));
			TestTrue(TEXT("Restates output"), Message.Contains(FString::Printf(TEXT("output[%d]"), ToLowerPin.IndexId)));
			TestTrue(TEXT("Restates input"), Message.Contains(FString::Printf(TEXT("input[%d]"), PrintPin.IndexId)));
			TestTrue(TEXT("Lists connections"), Message.Contains(TEXT("Connections on")));

			// A real connection elsewhere is surfaced to guide self-correction.
			UEdGraphNode* TickEvent = UBlueprintToolset::FindNodes(Graph)[2];
			const FBlueprintPinID TickExec = NodeInfo(TickEvent).OutputPins[1].PinId;
			const FBlueprintPinID PrintExecIn = NodeInfo(PrintNode).InputPins[0].PinId;
			UBlueprintToolset::ConnectPins(TickExec, PrintExecIn);
			Message = CaptureError([&]() { UBlueprintToolset::DisconnectPins(ToLowerPin, PrintPin); });
			TestTrue(TEXT("Still not connected"), Message.Contains(TEXT("are not connected")));
			TestTrue(TEXT("Shows the real wiring"), Message.Contains(TEXT(" -> ")));
		});

		It(TEXT("resolving an out-of-range pin index raises, listing available pins by index"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* ToLowerNode = UBlueprintToolset::CreateNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint(100, 200));
			FBlueprintPinID BadPin = NodeInfo(ToLowerNode).InputPins[0].PinId;
			BadPin.IndexId = 99;
			const FString Message = CaptureError([&]() { UBlueprintToolset::GetPinValue(BadPin); });
			TestTrue(TEXT("Mentions index 99"), Message.Contains(TEXT("index 99")));
			TestTrue(TEXT("Mentions input[0]"), Message.Contains(TEXT("input[0]")));
		});
	});

	// -------------------------------------------------------------------------
	// Comment boxes
	// -------------------------------------------------------------------------

	Describe(TEXT("Comment boxes"), [this]()
	{
		It(TEXT("creates a standalone box at the rect's position and size, with a valid unique guid"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode_Comment* CommentA = UBlueprintToolset::AddCommentBox(Graph, TEXT("A"), {}, FBox2D(FVector2D(100, 200), FVector2D(500, 400)), 50);
			TestNotNull(TEXT("Created"), CommentA);
			TestEqual(TEXT("Positioned at rect min"), CommentA->NodePosX, 100);
			TestEqual(TEXT("Positioned at rect min y"), CommentA->NodePosY, 200);

			UEdGraphNode_Comment* CommentB = UBlueprintToolset::AddCommentBox(Graph, TEXT("B"), {}, FBox2D(FVector2D(0, 0), FVector2D(600, 300)), 50);
			TestNotEqual(TEXT("Unique guid"), CommentA->NodeGuid, CommentB->NodeGuid);
			TestTrue(TEXT("Guid A valid"), CommentA->NodeGuid.IsValid());
			TestTrue(TEXT("Guid B valid"), CommentB->NodeGuid.IsValid());
		});

		It(TEXT("raises when given neither nodes nor a rect"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddCommentBox(Graph, TEXT("Nowhere"), {}, {}, 50); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("lists, gets/sets text on, and removes comment boxes"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			TestEqual(TEXT("None initially"), UBlueprintToolset::ListCommentBoxes(Graph).Num(), 0);
			UEdGraphNode_Comment* A = UBlueprintToolset::AddCommentBox(Graph, TEXT("A"), {}, FBox2D(FVector2D(0, 0), FVector2D(400, 200)), 50);
			UEdGraphNode_Comment* B = UBlueprintToolset::AddCommentBox(Graph, TEXT("B"), {}, FBox2D(FVector2D(500, 0), FVector2D(900, 200)), 50);
			TArray<UEdGraphNode_Comment*> Boxes = UBlueprintToolset::ListCommentBoxes(Graph);
			TestTrue(TEXT("Has A"), Boxes.Contains(A));
			TestTrue(TEXT("Has B"), Boxes.Contains(B));
			TestEqual(TEXT("Count"), Boxes.Num(), 2);

			TestEqual(TEXT("Initial text"), UBlueprintToolset::GetCommentBoxText(A), FString(TEXT("A")));
			UBlueprintToolset::SetCommentBoxText(A, TEXT("Updated"));
			TestEqual(TEXT("Updated text"), UBlueprintToolset::GetCommentBoxText(A), FString(TEXT("Updated")));

			UBlueprintToolset::RemoveCommentBox(A);
			TestFalse(TEXT("Removed"), UBlueprintToolset::ListCommentBoxes(Graph).Contains(A));
		});

		It(TEXT("group mode wraps the given nodes, queryable via get_nodes_in_comment_box"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* NodeA = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(100, 100));
			UEdGraphNode* NodeB = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(500, 100));
			TArray<UEdGraphNode*> Members { NodeA, NodeB };
			UEdGraphNode_Comment* Comment = WrapInBox(Graph, TEXT("Group"), Members);
			TestTrue(TEXT("Listed"), UBlueprintToolset::ListCommentBoxes(Graph).Contains(Comment));
			TArray<UEdGraphNode*> Contained = UBlueprintToolset::GetNodesInCommentBox(Comment);
			TestTrue(TEXT("Contains A"), Contained.Contains(NodeA));
			TestTrue(TEXT("Contains B"), Contained.Contains(NodeB));
		});

		It(TEXT("GetNodesInCommentBox reads membership from the box's bounds when no editor has registered it (UE-403258)"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Inside = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(100, 100));
			UEdGraphNode* Outside = PlaceNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(1200, 100));
			UEdGraphNode_Comment* Box = AddBox(Graph, TEXT("Cold"), FBox2D(FVector2D(0, 0), FVector2D(600, 400)));
			UEdGraphNode_Comment* Nested = AddBox(Graph, TEXT("Nested"), FBox2D(FVector2D(50, 50), FVector2D(300, 300)));
			if (!TestNotNull(TEXT("Box"), Box) || !TestNotNull(TEXT("Nested"), Nested))
			{
				return;
			}
			// A freshly loaded asset carries no registered members until an editor touches the box.
			Box->ClearNodesUnderComment();
			const TArray<UEdGraphNode*> Contained = UBlueprintToolset::GetNodesInCommentBox(Box);
			TestTrue(TEXT("Contains the node inside the bounds"), Contained.Contains(Inside));
			TestFalse(TEXT("Leaves out the node outside the bounds"), Contained.Contains(Outside));
			TestFalse(TEXT("Leaves out the box itself"), Contained.Contains(Box));
			TestFalse(TEXT("Leaves out a nested box, as the DSL's comment-box read does"), Contained.Contains(Nested));
		});
	});

	// -------------------------------------------------------------------------
	// ArrangeNodes
	// -------------------------------------------------------------------------

	Describe(TEXT("ArrangeNodes"), [this]()
	{
		It(TEXT("arranges a chain of nodes so no two end up overlapping"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* NodeA = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UEdGraphNode* NodeB = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UEdGraphNode* NodeC = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UBlueprintToolset::ConnectPins(NodeInfo(NodeA).OutputPins[0].PinId, NodeInfo(NodeB).InputPins[0].PinId);
			UBlueprintToolset::ConnectPins(NodeInfo(NodeB).OutputPins[0].PinId, NodeInfo(NodeC).InputPins[0].PinId);

			TArray<UEdGraphNode*> ToArrange { NodeA, NodeB, NodeC };
			for (UEdGraphNode* Node : ToArrange)
			{
				UBlueprintToolset::SetNodePosition(Node, FIntPoint::ZeroValue);
			}

			UBlueprintToolset::ArrangeNodes(Graph, ToArrange);

			using namespace UE::EditorToolset;
			for (int32 i = 0; i < ToArrange.Num(); ++i)
			{
				for (int32 j = i + 1; j < ToArrange.Num(); ++j)
				{
					const FIntPoint PosI = NodeInfo(ToArrange[i]).Position;
					const FIntPoint PosJ = NodeInfo(ToArrange[j]).Position;
					const bool bSeparated = FMath::Abs(PosI.X - PosJ.X) >= LayeredLayout::HorizontalGap
						|| FMath::Abs(PosI.Y - PosJ.Y) >= LayeredLayout::VerticalGap;
					TestTrue(TEXT("Nodes do not overlap"), bSeparated);
				}
			}
		});

		It(TEXT("keeps a selection disconnected from the rest of the graph near its original position"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);

			// Stands in for unrelated content elsewhere in the graph that a relocated,
			// disconnected selection could otherwise land on top of.
			UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);

			UEdGraphNode* NodeA = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(3000, 3000));
			UEdGraphNode* NodeB = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(3000, 3000));
			UBlueprintToolset::ConnectPins(NodeInfo(NodeA).OutputPins[0].PinId, NodeInfo(NodeB).InputPins[0].PinId);
			const FIntPoint OriginalPos = NodeInfo(NodeA).Position;

			UBlueprintToolset::ArrangeNodes(Graph, { NodeA, NodeB });

			TestEqual(TEXT("Reference node keeps its original position"), NodeInfo(NodeA).Position, OriginalPos);
			using namespace UE::EditorToolset;
			const FIntPoint PosA = NodeInfo(NodeA).Position;
			const FIntPoint PosB = NodeInfo(NodeB).Position;
			const bool bSeparated = FMath::Abs(PosA.X - PosB.X) >= LayeredLayout::HorizontalGap
				|| FMath::Abs(PosA.Y - PosB.Y) >= LayeredLayout::VerticalGap;
			TestTrue(TEXT("Chain members are still separated from each other"), bSeparated);
		});

		It(TEXT("rebuilds a comment box to fit its members after arranging"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* NodeA = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UEdGraphNode* NodeB = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UBlueprintToolset::ConnectPins(NodeInfo(NodeA).OutputPins[0].PinId, NodeInfo(NodeB).InputPins[0].PinId);

			TArray<UEdGraphNode*> Members { NodeA, NodeB };
			UEdGraphNode_Comment* Box = UBlueprintToolset::AddCommentBox(Graph, TEXT("Group"), Members, {}, 50);
			TestNotNull(TEXT("Box created"), Box);

			// Scramble the members so arrange has real work to do.
			UBlueprintToolset::SetNodePosition(NodeA, FIntPoint(500, 500));
			UBlueprintToolset::SetNodePosition(NodeB, FIntPoint(-300, 900));

			UBlueprintToolset::ArrangeNodes(Graph, Members);

			// Arranging rebuilds the box (a fresh widget adopts the new bounds), so fetch the
			// current one rather than the now-removed original.
			TArray<UEdGraphNode_Comment*> Boxes = UBlueprintToolset::ListCommentBoxes(Graph);
			TestEqual(TEXT("Box still exists"), Boxes.Num(), 1);
			TArray<UEdGraphNode*> Contained = UBlueprintToolset::GetNodesInCommentBox(Boxes[0]);
			TestTrue(TEXT("Contains A"), Contained.Contains(NodeA));
			TestTrue(TEXT("Contains B"), Contained.Contains(NodeB));
		});
	});

	// -------------------------------------------------------------------------
	// Node notes
	// -------------------------------------------------------------------------

	Describe(TEXT("Node notes"), [this]()
	{
		It(TEXT("get/set node note round-trips, and empty clears it"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			TestEqual(TEXT("Empty initially"), UBlueprintToolset::GetNodeNote(Node), FString());
			UBlueprintToolset::SetNodeNote(Node, TEXT("My annotation"));
			TestEqual(TEXT("Round trips"), UBlueprintToolset::GetNodeNote(Node), FString(TEXT("My annotation")));
			UBlueprintToolset::SetNodeNote(Node, TEXT(""));
			TestEqual(TEXT("Cleared"), UBlueprintToolset::GetNodeNote(Node), FString());
		});

		It(TEXT("get/set node note pinned round-trips"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UBlueprintToolset::SetNodeNote(Node, TEXT("Pinned note"));
			TestFalse(TEXT("Not pinned initially"), UBlueprintToolset::IsNodeNotePinned(Node));
			UBlueprintToolset::SetNodeNotePinned(Node, true);
			TestTrue(TEXT("Pinned"), UBlueprintToolset::IsNodeNotePinned(Node));
			UBlueprintToolset::SetNodeNotePinned(Node, false);
			TestFalse(TEXT("Unpinned"), UBlueprintToolset::IsNodeNotePinned(Node));
		});

		It(TEXT("the note verbs reject a comment box, naming it and pointing at the right verb, without touching its label"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode_Comment* Comment = UBlueprintToolset::AddCommentBox(Graph, TEXT("Keep Me"), {}, FBox2D(FVector2D(0, 0), FVector2D(400, 200)), 50);

			FString Message = CaptureError([&]() { UBlueprintToolset::SetNodeNote(Comment, TEXT("Clobbered")); });
			TestTrue(TEXT("Names the box"), Message.Contains(TEXT("Keep Me")));
			TestTrue(TEXT("Points at set_comment_box_text"), Message.Contains(TEXT("set_comment_box_text")));
			TestEqual(TEXT("Label untouched"), UBlueprintToolset::GetCommentBoxText(Comment), FString(TEXT("Keep Me")));

			Message = CaptureError([&]() { UBlueprintToolset::GetNodeNote(Comment); });
			TestTrue(TEXT("Points at get_comment_box_text"), Message.Contains(TEXT("get_comment_box_text")));

			Message = CaptureError([&]() { UBlueprintToolset::IsNodeNotePinned(Comment); });
			TestTrue(TEXT("No note bubble (get pinned)"), Message.Contains(TEXT("no note bubble")));
			Message = CaptureError([&]() { UBlueprintToolset::SetNodeNotePinned(Comment, true); });
			TestTrue(TEXT("No note bubble (set pinned)"), Message.Contains(TEXT("no note bubble")));
		});

		It(TEXT("the comment-box guard leaves a normal K2 node's note path alone"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			UBlueprintToolset::SetNodeNote(Node, TEXT("Still fine"));
			TestEqual(TEXT("Round trips"), UBlueprintToolset::GetNodeNote(Node), FString(TEXT("Still fine")));
			UBlueprintToolset::SetNodeNotePinned(Node, true);
			TestTrue(TEXT("Pinned"), UBlueprintToolset::IsNodeNotePinned(Node));
		});
	});

	// -------------------------------------------------------------------------
	// Component events
	// -------------------------------------------------------------------------

	Describe(TEXT("Component events"), [this]()
	{
		It(TEXT("lists a component's bindable delegate events"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			USphereComponent* Sphere = AddSphereComponent(Blueprint);
			TArray<FString> Events = UBlueprintToolset::ListComponentEvents(Sphere);
			TestTrue(TEXT("Non-empty"), Events.Num() > 0);
			TestTrue(TEXT("Has OnComponentBeginOverlap"), Events.Contains(TEXT("OnComponentBeginOverlap")));
			TestTrue(TEXT("Has OnComponentEndOverlap"), Events.Contains(TEXT("OnComponentEndOverlap")));
			TestTrue(TEXT("Has OnComponentHit"), Events.Contains(TEXT("OnComponentHit")));
		});

		It(TEXT("add_component_bound_event creates a node in the event graph, idempotently"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			USphereComponent* Sphere = AddSphereComponent(Blueprint);
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* First = UBlueprintToolset::AddComponentBoundEvent(Sphere, TEXT("OnComponentBeginOverlap"), Graph);
			TestNotNull(TEXT("Created"), First);
			TestTrue(TEXT("Findable"), UBlueprintToolset::FindNodes(Graph).Contains(First));
			UEdGraphNode* Second = UBlueprintToolset::AddComponentBoundEvent(Sphere, TEXT("OnComponentBeginOverlap"), Graph);
			TestEqual(TEXT("Idempotent"), First, Second);
		});

		It(TEXT("add_component_bound_event binds a native component through the variable the editor finds for it, not a visible alias"), [this]()
		{
			// APlayerController's transform component is held by TransformComponent, which Blueprints cannot see, and aliased by RootComponent.
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("PlayerController"), APlayerController::StaticClass());
			UActorComponent* Transform = Blueprint->GeneratedClass->GetDefaultObject<APlayerController>()->GetRootComponent();
			if (!TestNotNull(TEXT("The native transform component"), Transform))
			{
				return;
			}
			const FName EditorVariable = FComponentEditorUtils::FindVariableNameGivenComponentInstance(Transform);
			TestEqual(TEXT("The editor finds the component as TransformComponent"), EditorVariable, FName(TEXT("TransformComponent")));
			UEdGraphNode* Node = nullptr;
			const FString Error = CaptureError([this, &Node, Transform, Blueprint]() { Node = UBlueprintToolset::AddComponentBoundEvent(Transform, TEXT("PhysicsVolumeChangedDelegate"), EventGraph(Blueprint)); });
			TestEqual(TEXT("No error"), Error, FString());
			const UK2Node_ComponentBoundEvent* Bound = Cast<UK2Node_ComponentBoundEvent>(Node);
			TestTrue(FString::Printf(TEXT("Bound through TransformComponent (got: %s)"), Bound ? *Bound->ComponentPropertyName.ToString() : TEXT("no node")),
				Bound && Bound->ComponentPropertyName == EditorVariable);
			TestTrue(TEXT("The editor's event menu finds the node"), Bound && FKismetEditorUtilities::FindBoundEventForComponent(Blueprint, TEXT("PhysicsVolumeChangedDelegate"), EditorVariable) == Bound);
			TestEqual(TEXT("Compiles"), CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); }), FString());
		});
		It(TEXT("add_component_bound_event binds an event on a component inherited from a parent Blueprint or a native class"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("Parent"));
			USphereComponent* ParentSphere = AddSphereComponent(Parent);
			UBlueprint* Child = CreateTestBlueprint(TEXT("Child"), Parent->GeneratedClass);
			UEdGraphNode* Node = nullptr;
			FString Error = CaptureError([this, &Node, ParentSphere, Child]() { Node = UBlueprintToolset::AddComponentBoundEvent(ParentSphere, TEXT("OnComponentBeginOverlap"), EventGraph(Child)); });
			TestEqual(TEXT("Parent Blueprint component: no error"), Error, FString());
			TestTrue(TEXT("Parent Blueprint component: bound in the child"), Node && Node->GetGraph() == EventGraph(Child));

			UBlueprint* CharacterBlueprint = CreateTestBlueprint(TEXT("Character"), ACharacter::StaticClass());
			UActorComponent* Capsule = CharacterBlueprint->GeneratedClass->GetDefaultObject<ACharacter>()->GetCapsuleComponent();
			Node = nullptr;
			Error = CaptureError([this, &Node, Capsule, CharacterBlueprint]() { Node = UBlueprintToolset::AddComponentBoundEvent(Capsule, TEXT("OnComponentHit"), EventGraph(CharacterBlueprint)); });
			TestEqual(TEXT("Native component: no error"), Error, FString());
			TestNotNull(TEXT("Native component: bound"), Node);
		});
	});

	// -------------------------------------------------------------------------
	// Parent class / interfaces
	// -------------------------------------------------------------------------

	Describe(TEXT("GetParent/SetParent"), [this]()
	{
		It(TEXT("GetParent reports the Blueprint's parent class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			TestEqual(TEXT("Actor"), UBlueprintToolset::GetParent(Blueprint), (UClass*)AActor::StaticClass());
		});

		It(TEXT("SetParent reparents within the type family; rejects out-of-family or null"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::SetParent(Blueprint, APawn::StaticClass());
			TestEqual(TEXT("Reparented to Pawn"), UBlueprintToolset::GetParent(Blueprint), (UClass*)APawn::StaticClass());
			UBlueprintToolset::SetParent(Blueprint, AStaticMeshActor::StaticClass());
			TestEqual(TEXT("Reparented to sibling Actor subclass"), UBlueprintToolset::GetParent(Blueprint), (UClass*)AStaticMeshActor::StaticClass());

			FString Error = CaptureError([&]() { UBlueprintToolset::SetParent(Blueprint, nullptr); });
			TestFalse(TEXT("Null raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::SetParent(Blueprint, UObject::StaticClass()); });
			TestFalse(TEXT("Out of family raises"), Error.IsEmpty());
			// A Component is a distinct kind of out-of-family violation from bare UObject: it's a
			// real, concrete class family, just not an Actor's.
			Error = CaptureError([&]() { UBlueprintToolset::SetParent(Blueprint, UActorComponent::StaticClass()); });
			TestFalse(TEXT("Component class raises"), Error.IsEmpty());
			TestEqual(TEXT("Still the sibling class"), UBlueprintToolset::GetParent(Blueprint), (UClass*)AStaticMeshActor::StaticClass());
		});

		It(TEXT("SetParent keeps a placed instance when its transaction is undone"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ReparentUndo"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			PlaceActor(Blueprint->GeneratedClass);
			// Reinstancing replaces the instance with one of a new class, so instances are counted by the Blueprint that made their class.
			const auto Instances = [Blueprint]()
			{
				int32 Count = 0;
				for (TActorIterator<AActor> It(GEditor->GetEditorWorldContext().World()); It; ++It)
				{
					Count += It->GetClass()->ClassGeneratedBy == Blueprint ? 1 : 0;
				}
				return Count;
			};
			if (!TestEqual(TEXT("One placed instance"), Instances(), 1))
			{
				return;
			}

			TestEqual(TEXT("Reparents without raising"), CaptureError([Blueprint]() { UBlueprintToolset::SetParent(Blueprint, APawn::StaticClass()); }), FString());
			TestEqual(TEXT("Reparented to Pawn"), UBlueprintToolset::GetParent(Blueprint), (UClass*)APawn::StaticClass());
			TestEqual(TEXT("One placed instance after the reparent"), Instances(), 1);
			GEditor->UndoTransaction();
			TestEqual(TEXT("The undo restores the parent"), UBlueprintToolset::GetParent(Blueprint), (UClass*)AActor::StaticClass());
			TestEqual(TEXT("One placed instance after the undo"), Instances(), 1);
			for (TActorIterator<AActor> It(GEditor->GetEditorWorldContext().World()); It; ++It)
			{
				if (It->GetClass()->ClassGeneratedBy == Blueprint)
				{
					DestroyPlacedActor(*It);
				}
			}
		});
		// A Blueprint whose parent class failed to load has a null ParentClass.
		It(TEXT("SetParent reparents a Blueprint whose parent class is missing, staying in its type family"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			Blueprint->ParentClass = nullptr;
			FString Error = CaptureError([&]() { UBlueprintToolset::SetParent(Blueprint, UActorComponent::StaticClass()); });
			TestTrue(TEXT("A component class is refused for an Actor Blueprint"), Error.Contains(TEXT("ActorComponent")));
			Error = CaptureError([&]() { UBlueprintToolset::SetParent(Blueprint, APawn::StaticClass()); });
			TestEqual(TEXT("No error"), Error, FString());
			TestEqual(TEXT("Reparented to Pawn"), UBlueprintToolset::GetParent(Blueprint), (UClass*)APawn::StaticClass());
		});

		It(TEXT("SetParent with a missing parent allows the parents the editor's reparent menu allows for the Blueprint's family"), [this]()
		{
			UBlueprint* ComponentBlueprint = CreateTestBlueprint(TEXT("MissingParentComponent"), UActorComponent::StaticClass());
			ComponentBlueprint->ParentClass = nullptr;
			TestFalse(TEXT("A component Blueprint refuses a class outside the component hierarchy"), UBlueprintEditorLibrary::CanReparentBlueprint(ComponentBlueprint, UObject::StaticClass()));
			TestTrue(TEXT("A component Blueprint takes SceneComponent"), UBlueprintEditorLibrary::CanReparentBlueprint(ComponentBlueprint, USceneComponent::StaticClass()));

			UBlueprint* ActorBlueprint = CreateActorBlueprint(TEXT("MissingParentActor"));
			ActorBlueprint->ParentClass = nullptr;
			TestFalse(TEXT("An Actor Blueprint refuses LevelScriptActor"), UBlueprintEditorLibrary::CanReparentBlueprint(ActorBlueprint, ALevelScriptActor::StaticClass()));
			TestTrue(TEXT("An Actor Blueprint takes Pawn"), UBlueprintEditorLibrary::CanReparentBlueprint(ActorBlueprint, APawn::StaticClass()));

			ULevelScriptBlueprint* LevelBlueprint = GEditor->GetEditorWorldContext().World()->PersistentLevel->GetLevelScriptBlueprint();
			if (TestNotNull(TEXT("The editor level's Level Blueprint"), LevelBlueprint))
			{
				check(LevelBlueprint);
				TGuardValue<TSubclassOf<UObject>> MissingParent(LevelBlueprint->ParentClass, TSubclassOf<UObject>());
				TestTrue(TEXT("A Level Blueprint takes LevelScriptActor"), UBlueprintEditorLibrary::CanReparentBlueprint(LevelBlueprint, ALevelScriptActor::StaticClass()));
				TestFalse(TEXT("A Level Blueprint refuses an ordinary Actor class"), UBlueprintEditorLibrary::CanReparentBlueprint(LevelBlueprint, APawn::StaticClass()));
			}
		});

		It(TEXT("SetParent with a missing parent refuses a transient Blueprint class"), [this]()
		{
			UBlueprint* ActorBlueprint = CreateActorBlueprint(TEXT("MissingParentTransient"));
			ActorBlueprint->ParentClass = nullptr;
			UBlueprint* TransientBlueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_BlueprintToolsetTest_Transient")),
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			UClass* TransientClass = TransientBlueprint ? TransientBlueprint->GeneratedClass.Get() : nullptr;
			if (!TestTrue(TEXT("A transient, non-native class"), TransientClass && !TransientClass->IsNative() && TransientClass->GetPackage() == GetTransientPackage()))
			{
				return;
			}
			const FString Error = CaptureError([ActorBlueprint, TransientClass]() { UBlueprintToolset::SetParent(ActorBlueprint, TransientClass); });
			TestTrue(FString::Printf(TEXT("Refused (got: %s)"), *Error), Error.Contains(TEXT("is not a valid parent")));
			TestNull(TEXT("Parent still missing"), UBlueprintToolset::GetParent(ActorBlueprint));
		});
		// Older non-Actor Blueprints can keep a construction script, so it does not mark an Actor Blueprint.
		It(TEXT("SetParent keeps a non-Actor Blueprint with a construction script in its family when its parent class is missing"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("Component"), UActorComponent::StaticClass());
			if (!Blueprint->SimpleConstructionScript)
			{
				Blueprint->SimpleConstructionScript = NewObject<USimpleConstructionScript>(Blueprint->GeneratedClass);
			}
			Blueprint->ParentClass = nullptr;
			FString Error = CaptureError([Blueprint]() { UBlueprintToolset::SetParent(Blueprint, AActor::StaticClass()); });
			TestTrue(TEXT("An Actor class is refused for a component Blueprint"), Error.Contains(TEXT("is not a valid parent")));
			TestNull(TEXT("Parent still missing"), UBlueprintToolset::GetParent(Blueprint));
			Error = CaptureError([Blueprint]() { UBlueprintToolset::SetParent(Blueprint, USceneComponent::StaticClass()); });
			TestEqual(TEXT("No error"), Error, FString());
			TestEqual(TEXT("Reparented to SceneComponent"), UBlueprintToolset::GetParent(Blueprint), (UClass*)USceneComponent::StaticClass());
		});
	});

	Describe(TEXT("Placed actors"), [this]()
	{
		It(TEXT("CreateFromActor makes a Blueprint from a placed actor, and ApplyInstanceChanges copies an instance's edits to the class defaults and other instances"), [this]()
		{
			const FString MountPoint = TEXT("/BlueprintToolsetPlacedActorTest/");
			const FString MountDir = FPaths::AutomationTransientDir() / TEXT("BlueprintToolsetPlacedActorTest");
			IFileManager::Get().MakeDirectory(*MountDir, true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);

			UBlueprint* Blueprint = CreateBlueprintWithPlacedInstances(MountPoint, TEXT("BP_FromActor"));
			if (TestNotNull(TEXT("Created from the actor"), Blueprint))
			{
				check(Blueprint);
				TestEqual(TEXT("Parent is the actor's class"), Blueprint->ParentClass.Get(), (UClass*)AStaticMeshActor::StaticClass());
				TestTrue(TEXT("Class defaults copied from the actor"), Blueprint->GeneratedClass->GetDefaultObject<AActor>()->Tags.Contains(FName(TEXT("FromLevel"))));

				TArray<AActor*> Instances = PlacedActorsOf(Blueprint->GeneratedClass);
				if (TestEqual(TEXT("Two placed instances"), Instances.Num(), 2))
				{
					Instances[0]->Modify();
					Instances[0]->Tags.Add(TEXT("Applied"));
					const int32 Changed = UBlueprintToolset::ApplyInstanceChanges(Instances[0]);
					TestTrue(TEXT("Reports changed properties"), Changed > 0);
					TestTrue(TEXT("Class defaults have the edit"), Blueprint->GeneratedClass->GetDefaultObject<AActor>()->Tags.Contains(FName(TEXT("Applied"))));
					for (AActor* Instance : PlacedActorsOf(Blueprint->GeneratedClass))
					{
						TestTrue(FString::Printf(TEXT("%s has the edit"), *Instance->GetName()), Instance->Tags.Contains(FName(TEXT("Applied"))));
					}
				}
				DestroyPlacedActors(Blueprint->GeneratedClass);
				ObjectTools::ForceDeleteObjects({Blueprint}, false);
			}
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		});

		It(TEXT("CreateFromActor puts the replacement for an actor of a sublevel in that sublevel, not in the current level"), [this]()
		{
			const FString MountPoint = TEXT("/BlueprintToolsetSublevelTest/");
			const FString MountDir = FPaths::AutomationTransientDir() / TEXT("BlueprintToolsetSublevelTest");
			IFileManager::Get().MakeDirectory(*MountDir, true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);

			UWorld* World = GEditor->GetEditorWorldContext().World();
			ULevel* CurrentLevel = World->GetCurrentLevel();
			ULevel* Sublevel = NewObject<ULevel>(World, TEXT("BlueprintToolsetTestSublevel"), RF_Transient);
			Sublevel->OwningWorld = World;
			// The editor's selection reads every level's BSP model.
			Sublevel->Model = NewObject<UModel>(Sublevel);
			Sublevel->Model->Initialize(nullptr, true);
			Sublevel->Initialize(FURL(nullptr));
			World->AddLevel(Sublevel);
			// As ULevel::AddToWorld leaves a loaded sublevel; actor iterators skip a level that is not visible.
			Sublevel->bIsVisible = true;
			FActorSpawnParameters SpawnParams;
			SpawnParams.OverrideLevel = Sublevel;
			SpawnParams.ObjectFlags = RF_Transactional;
			AActor* Source = World->SpawnActor<AActor>(AStaticMeshActor::StaticClass(), FTransform::Identity, SpawnParams);
			UBlueprint* Blueprint = nullptr;
			if (TestTrue(TEXT("The source is placed in a sublevel that is not current"), Source && Source->GetLevel() == Sublevel && CurrentLevel != Sublevel))
			{
				Blueprint = UBlueprintToolset::CreateFromActor(MountPoint, TEXT("BP_FromSublevel"), Source, true);
			}
			if (TestNotNull(TEXT("Created from the actor"), Blueprint))
			{
				check(Blueprint);
				const TArray<AActor*> Replacements = PlacedActorsOf(Blueprint->GeneratedClass);
				if (TestEqual(TEXT("One replacement"), Replacements.Num(), 1))
				{
					TestTrue(TEXT("The replacement is in the source's sublevel"), Replacements[0]->GetLevel() == Sublevel);
				}
				TestTrue(TEXT("The current level is unchanged"), World->GetCurrentLevel() == CurrentLevel);
				DestroyPlacedActors(Blueprint->GeneratedClass);
				ObjectTools::ForceDeleteObjects({Blueprint}, false);
			}
			for (AActor* Actor : TArray<AActor*>(Sublevel->Actors))
			{
				if (IsValid(Actor))
				{
					DestroyPlacedActor(Actor);
				}
			}
			World->RemoveLevel(Sublevel);
			// The undo buffer holds the sublevel's actors; drop it so the sublevel can be collected.
			GEditor->ResetTransaction(INVTEXT("BlueprintToolset sublevel test"));
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		});
		It(TEXT("CreateFromActor and ApplyInstanceChanges name the actor they cannot use"), [this]()
		{
			AActor* Native = PlaceActor(AStaticMeshActor::StaticClass());
			FString Error = CaptureError([Native]() { UBlueprintToolset::ApplyInstanceChanges(Native); });
			TestTrue(TEXT("A native actor names CreateFromActor"), Error.Contains(TEXT("CreateFromActor")));
			Error = CaptureError([]() { UBlueprintToolset::ApplyInstanceChanges(GetMutableDefault<AStaticMeshActor>()); });
			TestTrue(TEXT("A class default object is not placed"), Error.Contains(TEXT("not placed in a level")));
			Error = CaptureError([]() { UBlueprintToolset::CreateFromActor(TEXT("/Game/Unused"), TEXT("BP_Unused"), GetMutableDefault<AStaticMeshActor>(), false); });
			TestTrue(TEXT("CreateFromActor refuses a class default object"), Error.Contains(TEXT("not placed in a level")));
			Error = CaptureError([]() { UBlueprintToolset::CreateFromActor(TEXT("/Game/Unused"), TEXT("BP_Unused"), nullptr, false); });
			TestTrue(TEXT("Null actor raises"), Error.Contains(TEXT("Actor must not be null")));
			DestroyPlacedActor(Native);
		});
	});

	Describe(TEXT("Interfaces"), [this]()
	{
		It(TEXT("adds (idempotently), lists, and removes an interface"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("MyInterface"));
			UClass* InterfaceClass = Interface->GeneratedClass;
			TestFalse(TEXT("Not implemented yet"), UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(InterfaceClass));
			UBlueprintToolset::AddInterface(Blueprint, InterfaceClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Now implemented"), UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(InterfaceClass));
			// Idempotent: adding again is a no-op, not a duplicate.
			UBlueprintToolset::AddInterface(Blueprint, InterfaceClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Still one entry"), UBlueprintToolset::ListInterfaces(Blueprint, false).Num(), 1);
			UBlueprintToolset::RemoveInterface(Blueprint, InterfaceClass, false);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestFalse(TEXT("Removed"), UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(InterfaceClass));
		});

		It(TEXT("a function-shape interface member becomes an implementable function graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("MyFuncInterface"));
			UEdGraph* IfaceGraph = UBlueprintToolset::AddFunctionGraph(Interface, TEXT("GetValue"), {});
			UBlueprintToolset::AddFunctionParam(IfaceGraph, TEXT("Value"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Interface, false);
			UBlueprintToolset::AddInterface(Blueprint, Interface->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			bool bFound = false;
			for (const FBlueprintFunctionInfo& F : UBlueprintToolset::ListFunctions(Blueprint)) { bFound |= (F.Name.ToString() == TEXT("GetValue")); }
			TestTrue(TEXT("Function surfaced"), bFound);
			bool bGraphFound = false;
			for (UEdGraph* G : UBlueprintToolset::ListGraphs(Blueprint)) { bGraphFound |= (G->GetName() == TEXT("GetValue")); }
			TestTrue(TEXT("Graph surfaced"), bGraphFound);
		});

		It(TEXT("remove_interface can preserve or delete the implemented function graphs"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("MyKeepInterface"));
			UEdGraph* IfaceGraph = UBlueprintToolset::AddFunctionGraph(Interface, TEXT("DoThing"), {});
			UBlueprintToolset::AddFunctionParam(IfaceGraph, TEXT("Out"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Interface, false);
			UBlueprintToolset::AddInterface(Blueprint, Interface->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UBlueprintToolset::RemoveInterface(Blueprint, Interface->GeneratedClass, true);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			bool bGraphFound = false;
			for (UEdGraph* G : UBlueprintToolset::ListGraphs(Blueprint)) { bGraphFound |= (G->GetName() == TEXT("DoThing")); }
			TestTrue(TEXT("Preserved"), bGraphFound);

			UBlueprint* Blueprint2 = CreateActorBlueprint();
			UBlueprint* Interface2 = CreateInterfaceBlueprint(TEXT("MyDropInterface"));
			UEdGraph* IfaceGraph2 = UBlueprintToolset::AddFunctionGraph(Interface2, TEXT("DoThing"), {});
			UBlueprintToolset::AddFunctionParam(IfaceGraph2, TEXT("Out"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Interface2, false);
			UBlueprintToolset::AddInterface(Blueprint2, Interface2->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Blueprint2, false);
			UBlueprintToolset::RemoveInterface(Blueprint2, Interface2->GeneratedClass, false);
			UBlueprintToolset::CompileBlueprint(Blueprint2, false);
			bool bGraphFound2 = false;
			for (UEdGraph* G : UBlueprintToolset::ListGraphs(Blueprint2)) { bGraphFound2 |= (G->GetName() == TEXT("DoThing")); }
			TestFalse(TEXT("Deleted by default"), bGraphFound2);
		});

		It(TEXT("list_interfaces(include_inherited) reports an interface implemented by a parent Blueprint"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("MyInheritedInterface"));
			UBlueprint* Parent = CreateActorBlueprint(TEXT("ParentBP"));
			UBlueprintToolset::AddInterface(Parent, Interface->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprintToolset::SetParent(Blueprint, Parent->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestFalse(TEXT("Not in own list"), UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(Interface->GeneratedClass));
			TestTrue(TEXT("In inherited list"), UBlueprintToolset::ListInterfaces(Blueprint, true).Contains(Interface->GeneratedClass));
		});

		It(TEXT("add_interface rejects a non-interface class; remove_interface raises when not implemented"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Error = CaptureError([&]() { UBlueprintToolset::AddInterface(Blueprint, AActor::StaticClass()); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("MyUnusedInterface"));
			Error = CaptureError([&]() { UBlueprintToolset::RemoveInterface(Blueprint, Interface->GeneratedClass, false); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("add_interface names a non-interface or a non-Blueprintable interface in its refusal"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Error = CaptureError([&]() { UBlueprintToolset::AddInterface(Blueprint, AActor::StaticClass()); });
			TestTrue(TEXT("Says the class is not an interface"), Error.Contains(TEXT("Actor is not an interface")));
			Error = CaptureError([&]() { UBlueprintToolset::AddInterface(Blueprint, UNetworkPredictionInterface::StaticClass()); });
			TestTrue(TEXT("Says the interface cannot be implemented in Blueprints"),
				Error.Contains(TEXT("NetworkPredictionInterface")) && Error.Contains(TEXT("cannot be implemented in a Blueprint")));
			Error = CaptureError([&]() { UBlueprintToolset::AddInterface(Blueprint, nullptr); });
			TestTrue(TEXT("Says the interface is null"), Error.Contains(TEXT("InterfaceClass must not be null")));
			TestEqual(TEXT("Nothing implemented"), UBlueprintToolset::ListInterfaces(Blueprint, false).Num(), 0);
		});

		It(TEXT("add_interface refuses member-name conflicts before implementing anything, naming each conflict"), [this]()
		{
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("ConflictInterface"));
			for (const TCHAR* FunctionName : { TEXT("AlphaValue"), TEXT("BetaValue"), TEXT("GammaValue") })
			{
				UEdGraph* InterfaceGraph = UBlueprintToolset::AddFunctionGraph(Interface, FunctionName, {});
				UBlueprintToolset::AddFunctionParam(InterfaceGraph, TEXT("Value"), TEXT("int"), false, {});
			}
			UBlueprintToolset::CompileBlueprint(Interface, false);

			UBlueprint* Parent = CreateActorBlueprint(TEXT("ConflictParent"));
			UBlueprintToolset::AddFunctionGraph(Parent, TEXT("GammaValue"), {});
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("ConflictChild"), Parent->GeneratedClass);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("AlphaValue"), TEXT("int"), {});
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("BetaValue"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TArray<FString> GraphsBefore;
			for (UEdGraph* Graph : UBlueprintToolset::ListGraphs(Blueprint)) { GraphsBefore.Add(Graph->GetName()); }

			const FString Error = CaptureError([&]() { UBlueprintToolset::AddInterface(Blueprint, Interface->GeneratedClass); });
			TestTrue(TEXT("Names the member variable conflict"), Error.Contains(TEXT("AlphaValue (a member variable)")));
			TestTrue(TEXT("Names the function graph conflict"), Error.Contains(TEXT("BetaValue (a graph)")));
			TestTrue(TEXT("Names the inherited conflict"), Error.Contains(TEXT("GammaValue (inherited from")));
			TestFalse(TEXT("Not implemented"), UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(Interface->GeneratedClass));
			TArray<FString> GraphsAfter;
			for (UEdGraph* Graph : UBlueprintToolset::ListGraphs(Blueprint)) { GraphsAfter.Add(Graph->GetName()); }
			TestEqual(TEXT("No graph added or renamed"), GraphsAfter, GraphsBefore);
		});
	});

	// -------------------------------------------------------------------------
	// Variables
	// -------------------------------------------------------------------------

	Describe(TEXT("Variables: add/list/remove/metadata"), [this]()
	{
		It(TEXT("adds member variables of various types, with tooltip and category"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			for (const TCHAR* TypeName : {TEXT("bool"), TEXT("int"), TEXT("float"), TEXT("string"), TEXT("Vector")})
			{
				UBlueprintToolset::AddVariable(Blueprint, FString(TEXT("My")) + TypeName, TypeName, {});
			}
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UObject* Cdo = Blueprint->GeneratedClass->GetDefaultObject();
			TestNotNull(TEXT("Compiled"), Cdo);

			FBlueprintAddVariableOptions Options;
			Options.Tooltip = FString(TEXT("Widget count."));
			Options.Category = FString(TEXT("Stats"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("AnnotatedInt"), TEXT("int"), Options);
			TestEqual(TEXT("Tooltip"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("AnnotatedInt"), nullptr), FString(TEXT("Widget count.")));
			TestEqual(TEXT("Category"), UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("AnnotatedInt"), nullptr), FString(TEXT("Stats")));
		});

		It(TEXT("adds struct member and local variables, with tooltip/category"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			FBlueprintAddVariableOptions Options;
			Options.Tooltip = FString(TEXT("Last hit result."));
			Options.Category = FString(TEXT("Combat"));
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("MyHitResult"), TBaseStructure<FHitResult>::Get(), Options);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Tooltip"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("MyHitResult"), nullptr), FString(TEXT("Last hit result.")));
			TestEqual(TEXT("Category"), UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("MyHitResult"), nullptr), FString(TEXT("Combat")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("LocalHitResult"), TBaseStructure<FHitResult>::Get(), LocalOptions);
			bool bFound = false;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false))
			{
				bFound |= (V.Name == TEXT("LocalHitResult"));
			}
			TestTrue(TEXT("Local struct variable listed"), bFound);
		});

		It(TEXT("adds an object reference member and local variable"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintAddVariableOptions Options;
			Options.Tooltip = FString(TEXT("Target actor reference."));
			Options.Category = FString(TEXT("References"));
			UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("MyActor"), AActor::StaticClass(), Options);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Tooltip"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("MyActor"), nullptr), FString(TEXT("Target actor reference.")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("LocalActor"), AActor::StaticClass(), LocalOptions);
			bool bFound = false;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false))
			{
				bFound |= (V.Name == TEXT("LocalActor"));
			}
			TestTrue(TEXT("Local object variable listed"), bFound);
		});

		It(TEXT("re-adding a variable (member, local, or param) with the same name and type is idempotent"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("MyHitResult"), TBaseStructure<FHitResult>::Get(), {});
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("MyHitResult"), TBaseStructure<FHitResult>::Get(), {});
			int32 Count = 0;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false)) { Count += (V.Name == TEXT("MyHitResult")); }
			TestEqual(TEXT("Exactly one"), Count, 1);

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalOptions; LocalOptions.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("LocalHit"), TBaseStructure<FHitResult>::Get(), LocalOptions);
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("LocalHit"), TBaseStructure<FHitResult>::Get(), LocalOptions);
			Count = 0;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false)) { Count += (V.Name == TEXT("LocalHit")); }
			TestEqual(TEXT("Exactly one local"), Count, 1);
		});

		It(TEXT("a variable name conflict with a different type raises, naming both types"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("MyHitResult"), TBaseStructure<FHitResult>::Get(), {});
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("MyHitResult"), TEXT("int"), {}); });
			TestTrue(TEXT("Names variable"), Error.Contains(TEXT("MyHitResult")));
			TestTrue(TEXT("Names existing type"), Error.Contains(TEXT("already exists as HitResult")));
			TestFalse(TEXT("Not the multi-kb field schema"), Error.Contains(TEXT("faceIndex")));
		});

		It(TEXT("a name an inherited member or a param already uses is refused, not renamed"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("Pawn"), APawn::StaticClass());
			FBlueprintAddVariableOptions WithTooltip;
			WithTooltip.Tooltip = FString(TEXT("Who hit us last"));
			FString Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("LastHitBy"), TEXT("int"), WithTooltip); });
			TestTrue(TEXT("Names the variable and its owner"), Error.Contains(TEXT("\"LastHitBy\"")) && Error.Contains(TEXT("Pawn")));
			TestEqual(TEXT("No member variable added"), Blueprint->NewVariables.Num(), 0);

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddFunctionParam(FuncGraph, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Amount"), TEXT("int"), LocalOptions); });
			TestTrue(TEXT("Names the local"), Error.Contains(TEXT("\"Amount\"")));
			TestEqual(TEXT("No local variable added"), UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false).Num(), 0);
		});

		It(TEXT("AddVariable sets a member's and a local's default value, and refuses one the type cannot take"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintAddVariableOptions MemberOptions;
			MemberOptions.DefaultValue = FString(TEXT("42"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Lives"), TEXT("int"), MemberOptions);
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Tick"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(Graph);
			LocalOptions.DefaultValue = FString(TEXT("0.5"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Ratio"), TEXT("float"), LocalOptions);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			const FIntProperty* LivesProperty = FindFProperty<FIntProperty>(Blueprint->GeneratedClass, TEXT("Lives"));
			UObject* Defaults = UBlueprintToolset::GetDefaultObject(Blueprint);
			TestTrue(TEXT("Member default"), LivesProperty && Defaults && LivesProperty->GetPropertyValue_InContainer(Defaults) == 42);
			const TOptional<FString> RatioDefault = UBlueprintGraphEditor::GetGraphEditor(Graph)->GetLocalVariableDefaultValue(TEXT("Ratio"));
			TestEqual(TEXT("Local default"), RatioDefault.Get(FString()), FString(TEXT("0.5")));

			FBlueprintAddVariableOptions BadOptions;
			BadOptions.DefaultValue = FString(TEXT("lots"));
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Coins"), TEXT("int"), BadOptions); });
			TestTrue(TEXT("Names the value and the variable"), Error.Contains(TEXT("\"lots\"")) && Error.Contains(TEXT("\"Coins\"")));
			TestEqual(TEXT("Not added"), FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, TEXT("Coins")), INDEX_NONE);
		});

		It(TEXT("RenameVariable renames a member and a local; their nodes follow and the local keeps its default"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Armor"), TEXT("int"), {});
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Heal"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(Graph);
			LocalOptions.DefaultValue = FString(TEXT("7"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Amount"), TEXT("int"), LocalOptions);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node_VariableGet* MemberGetter = Cast<UK2Node_VariableGet>(PlaceNode(EventGraph(Blueprint), TEXT("self.Health"), FIntPoint(0, 300)));
			UK2Node_VariableGet* LocalGetter = Cast<UK2Node_VariableGet>(PlaceNode(Graph, TEXT("local.Amount"), FIntPoint(0, 200)));
			if (!TestNotNull(TEXT("Member getter"), MemberGetter) || !TestNotNull(TEXT("Local getter"), LocalGetter))
			{
				return;
			}

			UBlueprintToolset::RenameVariable(Blueprint, TEXT("Health"), TEXT("Vitality"));
			UBlueprintToolset::RenameVariable(Blueprint, TEXT("Amount"), TEXT("Bonus"), Graph);
			const FString CompileError = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("Compiles"), CompileError, FString());
			TestTrue(TEXT("Member renamed"), FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, TEXT("Vitality")) != INDEX_NONE);
			TestEqual(TEXT("Member getter follows"), MemberGetter->GetVarName(), FName(TEXT("Vitality")));
			TestEqual(TEXT("Local getter follows"), LocalGetter->GetVarName(), FName(TEXT("Bonus")));
			const TOptional<FString> BonusDefault = UBlueprintGraphEditor::GetGraphEditor(Graph)->GetLocalVariableDefaultValue(TEXT("Bonus"));
			TestEqual(TEXT("Local keeps its default"), BonusDefault.Get(FString()), FString(TEXT("7")));

			FString Error = CaptureError([&]() { UBlueprintToolset::RenameVariable(Blueprint, TEXT("Vitality"), TEXT("Armor")); });
			TestTrue(TEXT("A taken name is refused"), Error.Contains(TEXT("\"Armor\" is already used")));
			Error = CaptureError([&]() { UBlueprintToolset::RenameVariable(Blueprint, TEXT("Missing"), TEXT("Other"), Graph); });
			TestTrue(TEXT("A missing local is named"), Error.Contains(TEXT("\"Missing\" not found")));
		});

		It(TEXT("RenameVariable updates getters, setters and references in other loaded Blueprints, and keeps a RepNotify function"), [this]()
		{
			UBlueprint* Owner = CreateActorBlueprint(TEXT("RenameOwner"));
			UBlueprintToolset::AddVariable(Owner, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::SetVariableReplication(Owner, TEXT("Health"), EBlueprintVariableReplication::RepNotify);
			UBlueprintToolset::CompileBlueprint(Owner, false);
			UK2Node_VariableGet* Getter = Cast<UK2Node_VariableGet>(PlaceNode(EventGraph(Owner), TEXT("self.Health"), FIntPoint(0, 300)));
			UK2Node_VariableSet* Setter = Cast<UK2Node_VariableSet>(PlaceNode(EventGraph(Owner), TEXT("set self.Health"), FIntPoint(0, 500)));
			UBlueprint* Reader = CreateActorBlueprint(TEXT("RenameReader"));
			UClass* OwnerClass = Owner->GeneratedClass;
			UK2Node_VariableGet* ExternalGetter = SpawnNode<UK2Node_VariableGet>(EventGraph(Reader),
				[OwnerClass](UK2Node_VariableGet* Node) { Node->VariableReference.SetExternalMember(TEXT("Health"), OwnerClass); });
			UK2Node_VariableSet* ExternalSetter = SpawnNode<UK2Node_VariableSet>(EventGraph(Reader),
				[OwnerClass](UK2Node_VariableSet* Node) { Node->VariableReference.SetExternalMember(TEXT("Health"), OwnerClass); });
			UBlueprintToolset::CompileBlueprint(Reader, false);
			if (!TestNotNull(TEXT("Getter"), Getter) || !TestNotNull(TEXT("Setter"), Setter))
			{
				return;
			}

			const FString Error = CaptureError([Owner]() { UBlueprintToolset::RenameVariable(Owner, TEXT("Health"), TEXT("Vitality")); });
			TestEqual(TEXT("Renames without raising"), Error, FString());
			TestTrue(TEXT("Member renamed"), HasVariable(Owner, TEXT("Vitality")));
			TestEqual(TEXT("Getter follows"), Getter->GetVarName(), FName(TEXT("Vitality")));
			TestEqual(TEXT("Setter follows"), Setter->GetVarName(), FName(TEXT("Vitality")));
			TestEqual(TEXT("Other Blueprint's getter follows"), ExternalGetter->GetVarName(), FName(TEXT("Vitality")));
			TestEqual(TEXT("Other Blueprint's setter follows"), ExternalSetter->GetVarName(), FName(TEXT("Vitality")));
			TestEqual(TEXT("Still RepNotify"), UBlueprintToolset::GetVariableReplication(Owner, TEXT("Vitality")), EBlueprintVariableReplication::RepNotify);
			const int32 Index = FBlueprintEditorUtils::FindNewVariableIndex(Owner, TEXT("Vitality"));
			TestEqual(TEXT("Keeps its notify function"), Index == INDEX_NONE ? FName() : Owner->NewVariables[Index].RepNotifyFunc, FName(TEXT("OnRep_Health")));
			TestEqual(TEXT("Owner compiles"), CaptureError([Owner]() { UBlueprintToolset::CompileBlueprint(Owner, true); }), FString());
			TestEqual(TEXT("Reader compiles"), CaptureError([Reader]() { UBlueprintToolset::CompileBlueprint(Reader, true); }), FString());
		});

		It(TEXT("ChangeVariableType retypes a member and a local; their nodes take the new type and the local's default is cleared"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Score"), TEXT("int"), {});
			UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Count"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintAddVariableOptions LocalOptions;
			LocalOptions.Graph = TObjectPtr<UEdGraph>(Graph);
			LocalOptions.DefaultValue = FString(TEXT("2"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Step"), TEXT("int"), LocalOptions);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node_VariableGet* MemberGetter = Cast<UK2Node_VariableGet>(PlaceNode(EventGraph(Blueprint), TEXT("self.Score"), FIntPoint(0, 300)));
			UK2Node_VariableGet* LocalGetter = Cast<UK2Node_VariableGet>(PlaceNode(Graph, TEXT("local.Step"), FIntPoint(0, 200)));
			if (!TestNotNull(TEXT("Member getter"), MemberGetter) || !TestNotNull(TEXT("Local getter"), LocalGetter))
			{
				return;
			}

			UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TEXT("Float"));
			UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Step"), TEXT("Array of String"), Graph);
			const FString CompileError = CaptureError([&]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("Compiles"), CompileError, FString());
			const UEdGraphPin* MemberPin = MemberGetter->GetValuePin();
			TestTrue(TEXT("Member getter is a float"), MemberPin && MemberPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
			const UEdGraphPin* LocalPin = LocalGetter->GetValuePin();
			TestTrue(TEXT("Local getter is a string array"), LocalPin && LocalPin->PinType.PinCategory == UEdGraphSchema_K2::PC_String && LocalPin->PinType.IsArray());
			const TOptional<FString> StepDefault = UBlueprintGraphEditor::GetGraphEditor(Graph)->GetLocalVariableDefaultValue(TEXT("Step"));
			TestEqual(TEXT("Local default cleared"), StepDefault.Get(TEXT("unset")), FString());

			const FString Error = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Missing"), TEXT("Integer")); });
			TestTrue(TEXT("A missing member is named"), Error.Contains(TEXT("\"Missing\" not found")));
		});

		It(TEXT("set_variable_instance_editable toggles without raising"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyInt"), TEXT("int"), {});
			UBlueprintToolset::SetVariableInstanceEditable(Blueprint, TEXT("MyInt"), true);
			UBlueprintToolset::SetVariableInstanceEditable(Blueprint, TEXT("MyInt"), false);
		});

		It(TEXT("variable read-only round-trips, gates writability, can be set on creation, and rejects locals and missing names"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			auto IsWritable = [this, Blueprint](const TCHAR* Name)
			{
				for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false))
				{
					if (V.Name == Name)
					{
						return V.bWritable;
					}
				}
				AddError(FString::Printf(TEXT("Variable %s not listed"), Name));
				return false;
			};

			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyInt"), TEXT("int"), {});
			TestFalse(TEXT("Not read-only by default"), UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("MyInt")));
			TestTrue(TEXT("Writable by default"), IsWritable(TEXT("MyInt")));

			UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("MyInt"), true);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Read-only after set"), UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("MyInt")));
			TestFalse(TEXT("Not writable once read-only"), IsWritable(TEXT("MyInt")));

			UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("MyInt"), false);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestFalse(TEXT("Not read-only after clear"), UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("MyInt")));
			TestTrue(TEXT("Writable again after clear"), IsWritable(TEXT("MyInt")));

			// Toggling the flag must change whether a setter is offered.
			UEdGraph* Graph = EventGraph(Blueprint);
			auto HasSetter = [Graph]()
			{
				return UBlueprintToolset::FindNodeReferences(Graph, TEXT("MyInt"), {}).ContainsByPredicate(
					[](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("set self.MyInt"); });
			};
			TestTrue(TEXT("Setter offered while writable"), HasSetter());
			UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("MyInt"), true);
			TestFalse(TEXT("Setter no longer offered once read-only"), HasSetter());
			UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("MyInt"), false);
			TestTrue(TEXT("Setter offered again after clear"), HasSetter());

			FBlueprintAddVariableOptions ReadOnlyOptions;
			ReadOnlyOptions.bReadOnly = true;
			UBlueprintToolset::AddVariable(Blueprint, TEXT("ConstInt"), TEXT("int"), ReadOnlyOptions);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Created read-only"), UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("ConstInt")));
			TestFalse(TEXT("Created read-only is not writable"), IsWritable(TEXT("ConstInt")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalReadOnlyOptions;
			LocalReadOnlyOptions.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			LocalReadOnlyOptions.bReadOnly = true;
			FString Error = CaptureError([Blueprint, &LocalReadOnlyOptions]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("LocalConst"), TEXT("int"), LocalReadOnlyOptions);
			});
			TestFalse(TEXT("Read-only local raises"), Error.IsEmpty());
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false))
			{
				TestNotEqual(TEXT("Rejected local was not added"), V.Name, FString(TEXT("LocalConst")));
			}

			Error = CaptureError([Blueprint]()
			{
				UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("DoesNotExist"), true);
			});
			TestFalse(TEXT("Set on missing name raises"), Error.IsEmpty());
			Error = CaptureError([Blueprint]()
			{
				UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("DoesNotExist"));
			});
			TestFalse(TEXT("Get on missing name raises"), Error.IsEmpty());
		});

		It(TEXT("variable replication round-trips, RepNotify creates OnRep_, missing name raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyInt"), TEXT("int"), {});
			TestEqual(TEXT("None by default"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("MyInt")), EBlueprintVariableReplication::None);
			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("MyInt"), EBlueprintVariableReplication::Replicated);
			TestEqual(TEXT("Replicated"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("MyInt")), EBlueprintVariableReplication::Replicated);
			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("MyInt"), EBlueprintVariableReplication::None);
			TestEqual(TEXT("Back to none"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("MyInt")), EBlueprintVariableReplication::None);

			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("MyInt"), EBlueprintVariableReplication::RepNotify);
			TestEqual(TEXT("RepNotify"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("MyInt")), EBlueprintVariableReplication::RepNotify);
			bool bHasOnRep = false;
			for (UEdGraph* G : UBlueprintToolset::ListGraphs(Blueprint)) { bHasOnRep |= (G->GetName() == TEXT("OnRep_MyInt")); }
			TestTrue(TEXT("OnRep_ graph created"), bHasOnRep);

			FString Error = CaptureError([&]() { UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("DoesNotExist"), EBlueprintVariableReplication::Replicated); });
			TestFalse(TEXT("Set on missing raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("DoesNotExist")); });
			TestFalse(TEXT("Get on missing raises"), Error.IsEmpty());
		});

		It(TEXT("GetVariableFlags/SetVariableFlags: every flag round-trips and reaches the compiled property"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Count"), TEXT("int"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Label"), TEXT("string"), {});
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("LabelOptions"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const FBlueprintVariableFlags Defaults = UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Count"));
			TestFalse(TEXT("Not exposed on spawn by default"), Defaults.bExposeOnSpawn.Get(true));
			TestFalse(TEXT("Not transient by default"), Defaults.bTransient.Get(true));
			TestEqual(TEXT("No units by default"), Defaults.Units.Get(TEXT("x")), FString());

			FBlueprintVariableFlags CountFlags;
			CountFlags.bExposeOnSpawn = true;
			CountFlags.bPrivate = true;
			CountFlags.bExposeToCinematics = true;
			CountFlags.bConfig = true;
			CountFlags.bTransient = true;
			CountFlags.bSaveGame = true;
			CountFlags.bAdvancedDisplay = true;
			CountFlags.bDeprecated = true;
			CountFlags.DeprecationMessage = FString(TEXT("Use Total"));
			CountFlags.SliderMin = FString(TEXT("0"));
			CountFlags.SliderMax = FString(TEXT("10"));
			CountFlags.ValueMin = FString(TEXT("-1"));
			CountFlags.ValueMax = FString(TEXT("20"));
			CountFlags.Units = FString(TEXT("cm"));
			CountFlags.bBitmask = true;
			CountFlags.BitmaskEnum = FString(TEXT("/Script/Engine.ECollisionChannel"));
			TestEqual(TEXT("Count flags set without raising"), CaptureError([Blueprint, CountFlags]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Count"), CountFlags); }), FString());
			FBlueprintVariableFlags LabelFlags;
			LabelFlags.GetOptions = FString(TEXT("LabelOptions"));
			LabelFlags.bMultiLine = true;
			TestEqual(TEXT("Label flags set without raising"), CaptureError([Blueprint, LabelFlags]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Label"), LabelFlags); }), FString());

			const FBlueprintVariableFlags Count = UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Count"));
			TestTrue(TEXT("Expose on spawn"), Count.bExposeOnSpawn.Get(false));
			TestTrue(TEXT("Private"), Count.bPrivate.Get(false));
			TestTrue(TEXT("Expose to cinematics"), Count.bExposeToCinematics.Get(false));
			TestTrue(TEXT("Config"), Count.bConfig.Get(false));
			TestTrue(TEXT("Transient"), Count.bTransient.Get(false));
			TestTrue(TEXT("SaveGame"), Count.bSaveGame.Get(false));
			TestTrue(TEXT("Advanced display"), Count.bAdvancedDisplay.Get(false));
			TestTrue(TEXT("Deprecated"), Count.bDeprecated.Get(false));
			TestEqual(TEXT("Deprecation message"), Count.DeprecationMessage.Get(FString()), FString(TEXT("Use Total")));
			TestEqual(TEXT("Slider min"), Count.SliderMin.Get(FString()), FString(TEXT("0")));
			TestEqual(TEXT("Slider max"), Count.SliderMax.Get(FString()), FString(TEXT("10")));
			TestEqual(TEXT("Value min"), Count.ValueMin.Get(FString()), FString(TEXT("-1")));
			TestEqual(TEXT("Value max"), Count.ValueMax.Get(FString()), FString(TEXT("20")));
			TestEqual(TEXT("Units, by full name"), Count.Units.Get(FString()), FString(TEXT("Centimeters")));
			TestTrue(TEXT("Bitmask"), Count.bBitmask.Get(false));
			TestEqual(TEXT("Bitmask enum"), Count.BitmaskEnum.Get(FString()), FString(TEXT("/Script/Engine.ECollisionChannel")));
			const FBlueprintVariableFlags Label = UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Label"));
			TestEqual(TEXT("Drop-down function"), Label.GetOptions.Get(FString()), FString(TEXT("LabelOptions")));
			TestTrue(TEXT("Multi-line"), Label.bMultiLine.Get(false));

			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const FProperty* CountProperty = FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("Count"));
			const FProperty* LabelProperty = FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("Label"));
			if (!TestNotNull(TEXT("Count property"), CountProperty) || !TestNotNull(TEXT("Label property"), LabelProperty))
			{
				return;
			}
			TestTrue(TEXT("Compiled transient, SaveGame and config"), CountProperty->HasAllPropertyFlags(CPF_Transient | CPF_SaveGame | CPF_Config | CPF_Deprecated));
			TestTrue(TEXT("Compiled expose on spawn"), CountProperty->GetBoolMetaData(FBlueprintMetadata::MD_ExposeOnSpawn));
			TestEqual(TEXT("Compiled clamp"), CountProperty->GetMetaData(TEXT("ClampMax")), FString(TEXT("20")));
			TestEqual(TEXT("Compiled units"), CountProperty->GetMetaData(TEXT("ForceUnits")), FString(TEXT("Centimeters")));
			TestTrue(TEXT("Compiled bitmask"), CountProperty->HasMetaData(FBlueprintMetadata::MD_Bitmask));
			TestEqual(TEXT("Compiled drop-down function"), LabelProperty->GetMetaData(FBlueprintMetadata::MD_GetOptions), FString(TEXT("LabelOptions")));

			FBlueprintVariableFlags Cleared;
			Cleared.bTransient = false;
			Cleared.bBitmask = false;
			Cleared.Units = FString();
			Cleared.SliderMax = FString();
			UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Count"), Cleared);
			const FBlueprintVariableFlags After = UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Count"));
			TestFalse(TEXT("Transient turned off"), After.bTransient.Get(true));
			TestFalse(TEXT("Bitmask turned off"), After.bBitmask.Get(true));
			TestEqual(TEXT("Turning off the bitmask clears its enum"), After.BitmaskEnum.Get(TEXT("x")), FString());
			TestEqual(TEXT("Units cleared"), After.Units.Get(TEXT("x")), FString());
			TestEqual(TEXT("Slider max cleared"), After.SliderMax.Get(TEXT("x")), FString());
			TestEqual(TEXT("Unset fields keep their value"), After.SliderMin.Get(FString()), FString(TEXT("0")));
			TestTrue(TEXT("Unset flags keep their value"), After.bSaveGame.Get(false));
		});

		It(TEXT("SetVariableFlags refuses a flag the variable's type cannot take, naming it, and changes nothing"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Label"), TEXT("string"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Speed"), TEXT("float"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Count"), TEXT("int"), {});
			UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("Target"), AActor::StaticClass(), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const auto ErrorFor = [this, Blueprint](const FString& Name, TFunction<void(FBlueprintVariableFlags&)> Fill)
			{
				FBlueprintVariableFlags Flags;
				Flags.bTransient = true;
				Fill(Flags);
				return CaptureError([Blueprint, Name, Flags]() { UBlueprintToolset::SetVariableFlags(Blueprint, Name, Flags); });
			};
			FString Error = ErrorFor(TEXT("Label"), [](FBlueprintVariableFlags& Flags) { Flags.SliderMin = FString(TEXT("0")); });
			TestTrue(TEXT("A range on a string is refused"), Error.Contains(TEXT("SliderMin does not apply to variable \"Label\"")));
			Error = ErrorFor(TEXT("Speed"), [](FBlueprintVariableFlags& Flags) { Flags.ValueMax = FString(TEXT("fast")); });
			TestTrue(TEXT("A range that is not a number is refused"), Error.Contains(TEXT("\"fast\" is not a number")));
			Error = ErrorFor(TEXT("Speed"), [](FBlueprintVariableFlags& Flags) { Flags.Units = FString(TEXT("furlongs")); });
			TestTrue(TEXT("An unknown unit is refused"), Error.Contains(TEXT("\"furlongs\" is not a unit")));
			Error = ErrorFor(TEXT("Speed"), [](FBlueprintVariableFlags& Flags) { Flags.bBitmask = true; });
			TestTrue(TEXT("A float bitmask is refused"), Error.Contains(TEXT("bBitmask does not apply to variable \"Speed\"")));
			Error = ErrorFor(TEXT("Count"), [](FBlueprintVariableFlags& Flags) { Flags.bBitmask = true; Flags.BitmaskEnum = FString(TEXT("Vector")); });
			TestTrue(TEXT("A bitmask enum that is not an enum is refused"), Error.Contains(TEXT("\"Vector\" does not name an enum")));
			Error = ErrorFor(TEXT("Label"), [](FBlueprintVariableFlags& Flags) { Flags.GetOptions = FString(TEXT("Missing")); });
			TestTrue(TEXT("A missing drop-down function is refused"), Error.Contains(TEXT("\"Missing\" not found")));
			Error = ErrorFor(TEXT("Count"), [](FBlueprintVariableFlags& Flags) { Flags.bMultiLine = true; });
			TestTrue(TEXT("Multi-line on an integer is refused"), Error.Contains(TEXT("bMultiLine does not apply")));
			Error = ErrorFor(TEXT("Target"), [](FBlueprintVariableFlags& Flags) { Flags.bConfig = true; });
			TestTrue(TEXT("Config on an object reference is refused"), Error.Contains(TEXT("bConfig does not apply")));
			Error = ErrorFor(TEXT("Missing"), [](FBlueprintVariableFlags&) {});
			TestTrue(TEXT("A missing variable is named"), Error.Contains(TEXT("\"Missing\" not found")));
			for (const TCHAR* Name : { TEXT("Label"), TEXT("Speed"), TEXT("Count"), TEXT("Target") })
			{
				TestFalse(FString::Printf(TEXT("%s is unchanged by the refused calls"), Name), UBlueprintToolset::GetVariableFlags(Blueprint, Name).bTransient.Get(true));
			}
		});

		It(TEXT("SetVariableFlags sets a replicated variable's condition and notify function, and refuses them on one that does not replicate"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Local"), TEXT("int"), {});
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("HandleHealth"), {});
			UEdGraph* WithParam = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("HandleWithParam"), {});
			UBlueprintToolset::AddFunctionParam(WithParam, TEXT("Value"), TEXT("int"), true, {});
			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("Health"), EBlueprintVariableReplication::Replicated);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			FBlueprintVariableFlags Flags;
			Flags.ReplicationCondition = EBlueprintReplicationCondition::OwnerOnly;
			Flags.RepNotifyFunction = FString(TEXT("HandleHealth"));
			TestEqual(TEXT("Sets without raising"), CaptureError([Blueprint, Flags]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), Flags); }), FString());
			const FBlueprintVariableFlags Read = UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Health"));
			TestEqual(TEXT("Condition reads back"), Read.ReplicationCondition.Get(EBlueprintReplicationCondition::None), EBlueprintReplicationCondition::OwnerOnly);
			TestEqual(TEXT("Notify function reads back"), Read.RepNotifyFunction.Get(FString()), FString(TEXT("HandleHealth")));
			TestEqual(TEXT("A notify function makes it RepNotify"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("Health")), EBlueprintVariableReplication::RepNotify);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const FProperty* Property = FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("Health"));
			if (TestNotNull(TEXT("Health property"), Property))
			{
				TestEqual(TEXT("Compiled notify function"), Property->RepNotifyFunc, FName(TEXT("HandleHealth")));
				TestEqual(TEXT("Compiled condition"), Property->GetBlueprintReplicationCondition(), COND_OwnerOnly);
			}
			FBlueprintVariableFlags NoNotify;
			NoNotify.RepNotifyFunction = FString();
			UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), NoNotify);
			TestEqual(TEXT("Clearing the notify function leaves it replicated"), UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("Health")), EBlueprintVariableReplication::Replicated);

			FBlueprintVariableFlags Condition;
			Condition.ReplicationCondition = EBlueprintReplicationCondition::SkipOwner;
			FString Error = CaptureError([Blueprint, Condition]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Local"), Condition); });
			TestTrue(TEXT("A condition on a variable that does not replicate is refused"), Error.Contains(TEXT("needs variable \"Local\" to be replicated")));
			FBlueprintVariableFlags Notify;
			Notify.RepNotifyFunction = FString(TEXT("HandleWithParam"));
			Error = CaptureError([Blueprint, Notify]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), Notify); });
			TestTrue(TEXT("A notify function with params is refused"), Error.Contains(TEXT("\"HandleWithParam\" takes params")));
			Notify.RepNotifyFunction = FString(TEXT("Missing"));
			Error = CaptureError([Blueprint, Notify]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), Notify); });
			TestTrue(TEXT("A missing notify function is refused"), Error.Contains(TEXT("\"Missing\" not found")));
		});

		It(TEXT("tooltip and category round-trip for member and local variables; missing name raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyInt"), TEXT("int"), {});
			TestEqual(TEXT("Empty tooltip"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("MyInt"), nullptr), FString());
			UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("MyInt"), TEXT("How many widgets are stocked."), nullptr);
			TestEqual(TEXT("Round trips"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("MyInt"), nullptr), FString(TEXT("How many widgets are stocked.")));
			UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("MyInt"), TEXT(""), nullptr);
			TestEqual(TEXT("Cleared"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("MyInt"), nullptr), FString());

			UBlueprintToolset::SetVariableCategory(Blueprint, TEXT("MyInt"), TEXT("Stats"), nullptr);
			TestEqual(TEXT("Category set"), UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("MyInt"), nullptr), FString(TEXT("Stats")));

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("LocalInt"), TEXT("int"), [&] { FBlueprintAddVariableOptions O; O.Graph = TObjectPtr<UEdGraph>(FuncGraph); return O; }());
			UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("LocalInt"), TEXT("A local counter."), FuncGraph);
			TestEqual(TEXT("Local tooltip"), UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("LocalInt"), FuncGraph), FString(TEXT("A local counter.")));
			UBlueprintToolset::SetVariableCategory(Blueprint, TEXT("LocalInt"), TEXT("Counters"), FuncGraph);
			TestEqual(TEXT("Local category"), UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("LocalInt"), FuncGraph), FString(TEXT("Counters")));

			FString Error = CaptureError([&]() { UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("DoesNotExist"), TEXT("oops"), nullptr); });
			TestFalse(TEXT("Set tooltip on missing raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("DoesNotExist"), nullptr); });
			TestFalse(TEXT("Get category on missing raises"), Error.IsEmpty());
		});

		It(TEXT("an invalid (non-function) graph on a variable-scoped tool raises only the real error, not a second misleading one"), [this]()
		{
			// Regression test for a dispatch-helper bug: VariableNames used to return a plain empty
			// array both when a scope genuinely has no variables and when FunctionGraphEditor already
			// raised for an invalid Graph - indistinguishable to AssertVariableExists/VariableCollision,
			// which then built a second, wrong error on top of the real one. The event graph is a
			// convenient invalid (non-function) Graph: it has no K2Node_FunctionEntry.
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);

			// AssertVariableExists path (Get/SetVariableTooltip, Get/SetVariableCategory).
			FString Error = CaptureError([&]() { UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("Anything"), Graph); });
			TestTrue(TEXT("Raises the real 'not a function graph' error"), Error.Contains(TEXT("is not a function graph")));
			TestFalse(TEXT("Does not also claim the variable was not found"), Error.Contains(TEXT("not found")));
			TestFalse(TEXT("Only one error is raised, not a second one piled on top"), Error.Contains(TEXT("\n")));

			Error = CaptureError([&]() { UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("Anything"), TEXT("oops"), Graph); });
			TestTrue(TEXT("Raises the real 'not a function graph' error"), Error.Contains(TEXT("is not a function graph")));
			TestFalse(TEXT("Does not also claim the variable was not found"), Error.Contains(TEXT("not found")));
			TestFalse(TEXT("Only one error is raised, not a second one piled on top"), Error.Contains(TEXT("\n")));

			// VariableCollision path (the AddVariable family, via AddVariableWithType).
			Error = CaptureError([&]() {
				FBlueprintAddVariableOptions Options;
				Options.Graph = TObjectPtr<UEdGraph>(Graph);
				UBlueprintToolset::AddVariable(Blueprint, TEXT("NewVar"), TEXT("int"), Options);
			});
			TestTrue(TEXT("Raises the real 'not a function graph' error"), Error.Contains(TEXT("is not a function graph")));
			TestFalse(TEXT("Does not also fail to add the local variable a second time"), Error.Contains(TEXT("Failed to add local variable")));
			TestFalse(TEXT("Only one error is raised, not a duplicate"), Error.Contains(TEXT("\n")));
		});

		It(TEXT("removes member and local variables, raising for a missing name or non-function graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("ToRemove"), TEXT("int"), {});
			UBlueprintToolset::RemoveVariable(Blueprint, TEXT("ToRemove"), nullptr);
			bool bFound = false;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false)) { bFound |= (V.Name == TEXT("ToRemove")); }
			TestFalse(TEXT("Removed"), bFound);

			FString Error = CaptureError([&]() { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("DoesNotExist"), nullptr); });
			TestFalse(TEXT("Missing member raises"), Error.IsEmpty());

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalOpt; LocalOpt.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("LocalToRemove"), TEXT("int"), LocalOpt);
			UBlueprintToolset::RemoveVariable(Blueprint, TEXT("LocalToRemove"), FuncGraph);
			bFound = false;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false)) { bFound |= (V.Name == TEXT("LocalToRemove")); }
			TestFalse(TEXT("Local removed"), bFound);
			Error = CaptureError([&]() { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("DoesNotExist"), FuncGraph); });
			TestFalse(TEXT("Missing local raises"), Error.IsEmpty());

			Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Local"), TEXT("int"), [&] { FBlueprintAddVariableOptions O; O.Graph = TObjectPtr<UEdGraph>(Graph); return O; }()); });
			TestFalse(TEXT("Add local on event graph raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, Graph, false); });
			TestFalse(TEXT("List local on event graph raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("Local"), Graph); });
			TestFalse(TEXT("Remove local on event graph raises"), Error.IsEmpty());
		});

		It(TEXT("removes a member variable from a Blueprint with no event graph, such as a Property Interface"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			Blueprint->UbergraphPages.Reset();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("ToRemove"), TEXT("int"), {});
			FString Error = CaptureError([&]() { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("ToRemove"), nullptr); });
			TestTrue(TEXT("Removed"), Error.IsEmpty() && UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false).IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("DoesNotExist"), nullptr); });
			TestTrue(TEXT("Missing member raises the not-found error"), Error.Contains(TEXT("not found")));
		});

		It(TEXT("list_variables: member, local, and component scopes; writability; inherited; scope/graph mismatches"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyInt"), TEXT("int"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyFloat"), TEXT("float"), {});
			TArray<FBlueprintVariableInfo> Members = UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false);
			TestEqual(TEXT("Two member variables"), Members.Num(), 2);

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("MyFunction"), {});
			FBlueprintAddVariableOptions LocalOpt; LocalOpt.Graph = TObjectPtr<UEdGraph>(FuncGraph);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("LocalInt"), TEXT("int"), LocalOpt);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("LocalFloat"), TEXT("float"), LocalOpt);
			TArray<FBlueprintVariableInfo> Locals = UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, false);
			TestEqual(TEXT("Two local variables"), Locals.Num(), 2);
			for (const FBlueprintVariableInfo& V : Locals) { TestTrue(TEXT("Locals always writable"), V.bWritable); }

			// Own member variables and SCS components are writable.
			for (const FBlueprintVariableInfo& V : Members) { TestTrue(TEXT("Own members writable"), V.bWritable); }

			// Inherited: InitialLifeSpan is readable-only, CustomTimeDilation is writable,
			// bNetTemporary and PrimaryActorTick are unexposed entirely.
			TArray<FBlueprintVariableInfo> Inherited = UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Member, nullptr, true);
			bool bLifeSpanFound = false, bLifeSpanWritable = true, bDilationFound = false, bDilationWritable = false;
			bool bNetTemporaryFound = false, bTickFound = false;
			for (const FBlueprintVariableInfo& V : Inherited)
			{
				if (V.Name == TEXT("/Script/Engine.Actor.InitialLifeSpan")) { bLifeSpanFound = true; bLifeSpanWritable = V.bWritable; }
				if (V.Name == TEXT("/Script/Engine.Actor.CustomTimeDilation")) { bDilationFound = true; bDilationWritable = V.bWritable; }
				bNetTemporaryFound |= (V.Name == TEXT("/Script/Engine.Actor.bNetTemporary"));
				bTickFound |= (V.Name == TEXT("/Script/Engine.Actor.PrimaryActorTick"));
			}
			TestTrue(TEXT("InitialLifeSpan found"), bLifeSpanFound);
			TestFalse(TEXT("InitialLifeSpan read-only"), bLifeSpanWritable);
			TestTrue(TEXT("CustomTimeDilation found"), bDilationFound);
			TestTrue(TEXT("CustomTimeDilation writable"), bDilationWritable);
			TestFalse(TEXT("bNetTemporary unexposed"), bNetTemporaryFound);
			TestFalse(TEXT("PrimaryActorTick unexposed"), bTickFound);

			// A Character exercises unexposed (ArrowComponent) + read-only (Capsule/Mesh/Movement) components.
			UBlueprint* CharacterBp = CreateTestBlueprint(TEXT("CharList"), ACharacter::StaticClass());
			TArray<FBlueprintVariableInfo> CompInfos = UBlueprintToolset::ListVariables(CharacterBp, EBlueprintVariableScope::Component, nullptr, false);
			bool bArrowFound = false;
			TOptional<bool> CapsuleWritable, MeshWritable, MovementWritable;
			for (const FBlueprintVariableInfo& V : CompInfos)
			{
				bArrowFound |= (V.Name == TEXT("ArrowComponent"));
				if (V.Name == TEXT("CapsuleComponent")) { CapsuleWritable = V.bWritable; }
				if (V.Name == TEXT("Mesh")) { MeshWritable = V.bWritable; }
				if (V.Name == TEXT("CharacterMovement")) { MovementWritable = V.bWritable; }
			}
			TestFalse(TEXT("ArrowComponent not listed"), bArrowFound);
			TestTrue(TEXT("CapsuleComponent listed"), CapsuleWritable.IsSet());
			TestFalse(TEXT("CapsuleComponent read-only"), CapsuleWritable.Get(true));

			// include_inherited only applies to MEMBER scope.
			FString Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Component, nullptr, true); });
			TestFalse(TEXT("Component+include_inherited raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, FuncGraph, true); });
			TestFalse(TEXT("Local+include_inherited raises"), Error.IsEmpty());

			// Scope/graph mismatches.
			Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Local, nullptr, false); });
			TestFalse(TEXT("Local with no graph raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Member, FuncGraph, false); });
			TestFalse(TEXT("Member with a graph raises"), Error.IsEmpty());
			Error = CaptureError([&]() { UBlueprintToolset::ListVariables(Blueprint, EBlueprintVariableScope::Component, FuncGraph, false); });
			TestFalse(TEXT("Component with a graph raises"), Error.IsEmpty());
		});

		It(TEXT("array/set/map container types on the AddVariable family produce real container-typed properties"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintAddVariableOptions ArrayOpt; ArrayOpt.ContainerType = EBlueprintContainerType::Array;
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyIntArray"), TEXT("int"), ArrayOpt);
			UBlueprintToolset::AddStructVariable(Blueprint, TEXT("MyHitArray"), TBaseStructure<FHitResult>::Get(), ArrayOpt);
			UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("MyActorArray"), AActor::StaticClass(), ArrayOpt);

			FBlueprintAddVariableOptions SetOpt; SetOpt.ContainerType = EBlueprintContainerType::Set;
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyIntSet"), TEXT("int"), SetOpt);

			FBlueprintAddVariableOptions MapOpt; MapOpt.ContainerType = EBlueprintContainerType::Map;
			UBlueprintToolset::AddVariable(Blueprint, TEXT("MyIntMap"), TEXT("int"), MapOpt);

			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UClass* GeneratedClass = Blueprint->GeneratedClass;

			TestNotNull(TEXT("MyIntArray is an array property"),
				CastField<FArrayProperty>(GeneratedClass->FindPropertyByName(TEXT("MyIntArray"))));
			TestNotNull(TEXT("MyHitArray (struct) is an array property"),
				CastField<FArrayProperty>(GeneratedClass->FindPropertyByName(TEXT("MyHitArray"))));
			TestNotNull(TEXT("MyActorArray (object) is an array property"),
				CastField<FArrayProperty>(GeneratedClass->FindPropertyByName(TEXT("MyActorArray"))));
			TestNotNull(TEXT("MyIntSet is a set property"),
				CastField<FSetProperty>(GeneratedClass->FindPropertyByName(TEXT("MyIntSet"))));
			TestNotNull(TEXT("MyIntMap is a map property"),
				CastField<FMapProperty>(GeneratedClass->FindPropertyByName(TEXT("MyIntMap"))));
		});

		It(TEXT("event dispatchers are excluded from list_variables, but still collide by name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDamaged"));
			bool bFound = false;
			for (const FBlueprintVariableInfo& V : UBlueprintToolset::ListVariables(Blueprint, {}, nullptr, false)) { bFound |= (V.Name == TEXT("OnDamaged")); }
			TestFalse(TEXT("Not listed"), bFound);
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("OnDamaged"), TEXT("int"), {}); });
			TestTrue(TEXT("Still collides"), Error.Contains(TEXT("already exists as")));
		});
	});

	// -------------------------------------------------------------------------
	// Type wording shared by AddVariable, AddFunctionParam and the DSL
	// -------------------------------------------------------------------------

	Describe(TEXT("TypeWording"), [this]()
	{
		It(TEXT("ClassSoftInterfaceMap"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("TypeWording"));
			ExpectTerminalType(TEXT("class reference"), AddedVariableType(Blueprint, TEXT("PawnClass"), TEXT("Pawn Class Reference")),
				UEdGraphSchema_K2::PC_Class, APawn::StaticClass());
			ExpectTerminalType(TEXT("soft object reference"), AddedVariableType(Blueprint, TEXT("SoftActor"), TEXT("Actor Soft Object Reference")),
				UEdGraphSchema_K2::PC_SoftObject, AActor::StaticClass());
			ExpectTerminalType(TEXT("soft class reference"), AddedVariableType(Blueprint, TEXT("SoftActorClass"), TEXT("Actor Soft Class Reference")),
				UEdGraphSchema_K2::PC_SoftClass, AActor::StaticClass());

			FEdGraphPinType InterfaceType;
			InterfaceType.PinCategory = UEdGraphSchema_K2::PC_Interface;
			InterfaceType.PinSubCategoryObject = UActorSoundParameterInterface::StaticClass();
			const FString InterfaceText = UE::BlueprintReferences::PinTypeToText(InterfaceType);
			ExpectTerminalType(InterfaceText, AddedVariableType(Blueprint, TEXT("SoundParameters"), InterfaceText),
				UEdGraphSchema_K2::PC_Interface, UActorSoundParameterInterface::StaticClass());

			const UEnum* Enum = StaticEnum<EEndPlayReason::Type>();
			const FString MapText = FString::Printf(TEXT("Map of %s Enum to Float"), *Enum->GetName());
			const TOptional<FEdGraphPinType> MapType = AddedVariableType(Blueprint, TEXT("ReasonWeights"), MapText);
			if (TestTrue(TEXT("map variable exists"), MapType.IsSet()))
			{
				TestEqual(TEXT("map container"), MapType->ContainerType, EPinContainerType::Map);
				TestEqual(TEXT("map key category"), MapType->PinCategory, UEdGraphSchema_K2::PC_Byte);
				TestEqual(TEXT("map key enum"), static_cast<const UObject*>(MapType->PinSubCategoryObject.Get()), static_cast<const UObject*>(Enum));
				TestEqual(TEXT("map value category"), MapType->PinValueType.TerminalCategory, UEdGraphSchema_K2::PC_Real);
				TestEqual(TEXT("map value precision"), MapType->PinValueType.TerminalSubCategory, UEdGraphSchema_K2::PC_Double);
			}

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TakesPawnClass"), {});
			const FString ParamError = CaptureError([FuncGraph]()
			{
				UBlueprintToolset::AddFunctionParam(FuncGraph, TEXT("PawnClass"), TEXT("Pawn Class Reference"), true, {});
			});
			TestEqual(TEXT("param: no error"), ParamError, FString());
			const UEdGraphPin* ParamPin = nullptr;
			for (const UEdGraphNode* Node : FuncGraph->Nodes)
			{
				if (const UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					ParamPin = Entry->FindPin(TEXT("PawnClass"), EGPD_Output);
				}
			}
			if (TestNotNull(TEXT("param added"), ParamPin) && ParamPin)
			{
				TestEqual(TEXT("param category"), ParamPin->PinType.PinCategory, UEdGraphSchema_K2::PC_Class);
				TestEqual(TEXT("param class"), static_cast<const UObject*>(ParamPin->PinType.PinSubCategoryObject.Get()), static_cast<const UObject*>(APawn::StaticClass()));
			}
		});

		It(TEXT("NonBlueprintTypeRefused"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("NonBlueprintType"));
			const FString TextError = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("ByText"), TEXT("LevelScriptActor Object Reference"), {});
			});
			TestTrue(FString::Printf(TEXT("wording names the class (got: %s)"), *TextError), TextError.Contains(TEXT("LevelScriptActor")));
			TestFalse(TEXT("no variable from wording"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("ByText")).IsSet());

			const FString ClassError = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("ByClass"), ALevelScriptActor::StaticClass(), {});
			});
			TestTrue(FString::Printf(TEXT("class argument names the class (got: %s)"), *ClassError), ClassError.Contains(TEXT("LevelScriptActor")));
			TestFalse(TEXT("no Integer variable from the class argument"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("ByClass")).IsSet());
		});

		It(TEXT("DisplayNameHint"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("DisplayNameHint"));
			const FString Error = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Primitive"), TEXT("Primitive Component Object Reference"), {});
			});
			TestTrue(FString::Printf(TEXT("AddVariable suggests the native spelling (got: %s)"), *Error),
				Error.Contains(TEXT("PrimitiveComponent Object Reference")));

			// The DSL reads :type through PinTypeFromText, so its error carries the same hint.
			FEdGraphPinType Type;
			FString DslError;
			TestFalse(TEXT("the display spelling does not read"),
				UE::BlueprintReferences::PinTypeFromText(TEXT("Array of Primitive Component Object Reference"), Type, DslError));
			TestTrue(FString::Printf(TEXT("PinTypeFromText suggests the native spelling (got: %s)"), *DslError),
				DslError.Contains(TEXT("PrimitiveComponent Object Reference")));
		});

		It(TEXT("ContainerConflictRefused"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ContainerConflict"));
			FBlueprintAddVariableOptions ArrayOptions;
			ArrayOptions.ContainerType = EBlueprintContainerType::Array;
			const FString ContainerError = CaptureError([Blueprint, &ArrayOptions]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Both"), TEXT("Array of Integer"), ArrayOptions);
			});
			TestTrue(FString::Printf(TEXT("container conflict names ContainerType (got: %s)"), *ContainerError), ContainerError.Contains(TEXT("ContainerType")));
			TestFalse(TEXT("no variable from the conflict"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Both")).IsSet());

			const FString ByRefError = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("ByRef"), TEXT("Integer (by ref)"), {});
			});
			TestTrue(FString::Printf(TEXT("by-ref names the suffix (got: %s)"), *ByRefError), ByRefError.Contains(TEXT("(by ref)")));
			TestNotEqual(TEXT("each refusal has its own message"), ByRefError, ContainerError);
			TestFalse(TEXT("no by-ref variable"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("ByRef")).IsSet());

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TakesInteger"), {});
			const FString ParamError = CaptureError([FuncGraph]()
			{
				UBlueprintToolset::AddFunctionParam(FuncGraph, TEXT("Value"), TEXT("Integer (by ref)"), true, {});
			});
			TestTrue(FString::Printf(TEXT("param by-ref points at bPassByReference (got: %s)"), *ParamError), ParamError.Contains(TEXT("bPassByReference")));
		});

		It(TEXT("ShorthandByRefRefused"), [this]()
		{
			// Shorthands are read only by the fallback path, so " (by ref)" must be refused before either path reads the type.
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ShorthandByRef"));
			const FString VariableError = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("ByRef"), TEXT("int (by ref)"), {});
			});
			TestTrue(FString::Printf(TEXT("variable by-ref refusal for a shorthand (got: %s)"), *VariableError),
				VariableError.Contains(TEXT("ends in \" (by ref)\", which a variable cannot be")));
			TestFalse(TEXT("no by-ref shorthand variable"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("ByRef")).IsSet());

			UEdGraph* FuncGraph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("TakesShorthand"), {});
			for (const TCHAR* TypeName : { TEXT("int (by ref)"), TEXT("Vector (by ref)") })
			{
				const FString ParamError = CaptureError([FuncGraph, TypeName]()
				{
					UBlueprintToolset::AddFunctionParam(FuncGraph, TEXT("Value"), TypeName, true, {});
				});
				TestTrue(FString::Printf(TEXT("param by-ref refusal for \"%s\" points at bPassByReference (got: %s)"), TypeName, *ParamError),
					ParamError.Contains(TEXT("ends in \" (by ref)\". Spell the type without it, and set Options.bPassByReference")));
			}
		});

		It(TEXT("UnknownTypeLeadsWithExamples"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("UnknownType"));
			const FString Error = CaptureError([Blueprint]()
			{
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Mystery"), TEXT("NoSuchTypeAnywhere"), {});
			});
			for (const TCHAR* Example : { TEXT("Integer"), TEXT("Pawn Class Reference"), TEXT("Map of") })
			{
				TestTrue(FString::Printf(TEXT("names %s (got: %s)"), Example, *Error), Error.Contains(Example));
			}
		});

		It(TEXT("BasicFloatIsReal"), [this]()
		{
			for (const TCHAR* Name : { TEXT("float"), TEXT("double") })
			{
				const FEdGraphPinType Type = UBlueprintEditorLibrary::GetBasicTypeByName(Name);
				TestEqual(FString::Printf(TEXT("%s is real"), Name), Type.PinCategory, UEdGraphSchema_K2::PC_Real);
			}
		});
	});

	Describe(TEXT("AddVariable"), [this]()
	{
		It(TEXT("LibraryRefused"), [this]()
		{
			UBlueprint* FunctionLibrary = CreateTypedBlueprint(TEXT("FunctionLibrary"), UBlueprintFunctionLibrary::StaticClass(), BPTYPE_FunctionLibrary);
			UBlueprint* MacroLibrary = CreateTypedBlueprint(TEXT("MacroLibrary"), AActor::StaticClass(), BPTYPE_MacroLibrary);
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("LibraryRefused"));
			for (UBlueprint* Blueprint : { FunctionLibrary, MacroLibrary, Interface })
			{
				if (!TestNotNull(TEXT("fixture created"), Blueprint))
				{
					continue;
				}
				const FString Error = CaptureError([Blueprint]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Count"), TEXT("Integer"), {}); });
				TestTrue(FString::Printf(TEXT("%s refuses (got: %s)"), *Blueprint->GetName(), *Error), Error.Contains(Blueprint->GetName()));
				TestFalse(FString::Printf(TEXT("%s holds no variable"), *Blueprint->GetName()),
					UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Count")).IsSet());
			}
		});

		It(TEXT("RefusesUnhashableSetFromContainerType"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("AddVariableUnhashableContainer"));
			FBlueprintAddVariableOptions SetOpt;
			SetOpt.ContainerType = EBlueprintContainerType::Set;
			const FString Error = CaptureError([Blueprint, &SetOpt]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("FlagSet"), TEXT("bool"), SetOpt); });
			TestTrue(FString::Printf(TEXT("refuses with the type-text wording (got: %s)"), *Error),
				Error.Contains(TEXT("Type \"Set of Boolean\" needs Boolean to be hashed as a set element")));
			TestFalse(TEXT("adds nothing"), HasVariable(Blueprint, TEXT("FlagSet")));

			const FString NameSetError = CaptureError([Blueprint, &SetOpt]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("TagSet"), TEXT("name"), SetOpt); });
			TestEqual(TEXT("a set of Name is accepted"), NameSetError, FString());
			const TOptional<FEdGraphPinType> SetType = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("TagSet"));
			TestTrue(TEXT("TagSet is a set of Name"), SetType.IsSet() && SetType->IsSet() && SetType->PinCategory == UEdGraphSchema_K2::PC_Name);

			// Options.ContainerType keys a map by String, so the shorthand can't name an unhashable key; an unhashable value is fine.
			FBlueprintAddVariableOptions MapOpt;
			MapOpt.ContainerType = EBlueprintContainerType::Map;
			const FString MapError = CaptureError([Blueprint, &MapOpt]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("FlagMap"), TEXT("bool"), MapOpt); });
			TestEqual(TEXT("a map of String to Boolean is accepted"), MapError, FString());
			const TOptional<FEdGraphPinType> MapType = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("FlagMap"));
			TestTrue(TEXT("FlagMap is a map keyed by String"), MapType.IsSet() && MapType->IsMap() && MapType->PinCategory == UEdGraphSchema_K2::PC_String);

			const FString CompileError = CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); });
			TestEqual(TEXT("compiles"), CompileError, FString());
			TestEqual(TEXT("up to date"), Blueprint->Status, BS_UpToDate);
		});
	});

	Describe(TEXT("ChangeVariableType"), [this]()
	{
		It(TEXT("IncludesContainer"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ChangeVariableType"));
			ExpectTerminalType(TEXT("added"), AddedVariableType(Blueprint, TEXT("Score"), TEXT("Integer")), UEdGraphSchema_K2::PC_Int, nullptr);
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Getter = PlaceNode(Graph, TEXT("self.Score"), FIntPoint(0, 0));
			UEdGraphNode* Setter = PlaceNode(Graph, TEXT("set self.Score"), FIntPoint(400, 0));
			if (!TestNotNull(TEXT("getter created"), Getter) || !TestNotNull(TEXT("setter created"), Setter))
			{
				return;
			}
			// The value pin of each node, which carries the variable's type.
			const auto ValuePinType = [](UEdGraphNode* Node, EEdGraphPinDirection Direction)
			{
				const UEdGraphPin* Pin = Node->FindPin(TEXT("Score"), Direction);
				return Pin ? Pin->PinType : FEdGraphPinType();
			};

			const FString ToArrayError = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TEXT("Array of Integer")); });
			TestEqual(TEXT("to array: no error"), ToArrayError, FString());
			const TOptional<FEdGraphPinType> ArrayType = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score"));
			if (TestTrue(TEXT("still a variable"), ArrayType.IsSet()))
			{
				TestEqual(TEXT("array container"), ArrayType->ContainerType, EPinContainerType::Array);
				TestEqual(TEXT("array element"), ArrayType->PinCategory, UEdGraphSchema_K2::PC_Int);
			}
			TestEqual(TEXT("getter refreshed to array"), ValuePinType(Getter, EGPD_Output).ContainerType, EPinContainerType::Array);
			TestEqual(TEXT("setter refreshed to array"), ValuePinType(Setter, EGPD_Input).ContainerType, EPinContainerType::Array);

			const FString BackError = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TEXT("Integer")); });
			TestEqual(TEXT("back: no error"), BackError, FString());
			ExpectTerminalType(TEXT("back"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score")), UEdGraphSchema_K2::PC_Int, nullptr);
			TestEqual(TEXT("getter refreshed back"), ValuePinType(Getter, EGPD_Output).ContainerType, EPinContainerType::None);
			TestEqual(TEXT("getter category back"), ValuePinType(Getter, EGPD_Output).PinCategory, UEdGraphSchema_K2::PC_Int);
			TestEqual(TEXT("setter refreshed back"), ValuePinType(Setter, EGPD_Input).ContainerType, EPinContainerType::None);

			const FString MissingError = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Scroe"), TEXT("Integer")); });
			TestTrue(FString::Printf(TEXT("unknown variable is named (got: %s)"), *MissingError), MissingError.Contains(TEXT("Scroe")));
			const FString BadTypeError = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TEXT("NoSuchTypeAnywhere")); });
			TestTrue(FString::Printf(TEXT("unknown type is named (got: %s)"), *BadTypeError), BadTypeError.Contains(TEXT("NoSuchTypeAnywhere")));
			ExpectTerminalType(TEXT("unchanged after refusals"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score")), UEdGraphSchema_K2::PC_Int, nullptr);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("compiles after the round trip"), Blueprint->Status, BS_UpToDate);
		});

		It(TEXT("RefusesAGraphOfAnotherBlueprint"), [this]()
		{
			const auto AddFunctionWithLocal = [this](const FString& Prefix)
			{
				UBlueprint* Blueprint = CreateActorBlueprint(Prefix);
				UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Tally"), {});
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				FBlueprintAddVariableOptions LocalOptions;
				LocalOptions.Graph = TObjectPtr<UEdGraph>(Graph);
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Count"), TEXT("int"), LocalOptions);
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return TPair<UBlueprint*, UEdGraph*>(Blueprint, Graph);
			};
			const auto LocalCategory = [](UBlueprint* Blueprint, UEdGraph* Graph)
			{
				const FBPVariableDescription* Local = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, TEXT("Count"));
				return Local ? Local->VarType.PinCategory : NAME_None;
			};
			const TPair<UBlueprint*, UEdGraph*> Named = AddFunctionWithLocal(TEXT("Named"));
			const TPair<UBlueprint*, UEdGraph*> Other = AddFunctionWithLocal(TEXT("Other"));

			const FString Error = CaptureError([&Named, &Other]() { UBlueprintToolset::ChangeVariableType(Named.Key, TEXT("Count"), TEXT("float"), Other.Value); });
			TestTrue(FString::Printf(TEXT("The graph's Blueprint is named (got: %s)"), *Error), Error.Contains(FString::Printf(TEXT("belongs to %s"), *Other.Key->GetName())));
			TestEqual(TEXT("The named Blueprint's local is still an integer"), LocalCategory(Named.Key, Named.Value), UEdGraphSchema_K2::PC_Int);
			TestEqual(TEXT("The other Blueprint's local is still an integer"), LocalCategory(Other.Key, Other.Value), UEdGraphSchema_K2::PC_Int);
		});
		It(TEXT("RefusesDispatcher"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ChangeVariableTypeDispatcher"));
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnScored"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const FString Error = CaptureError([Blueprint]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("OnScored"), TEXT("Integer")); });
			TestTrue(FString::Printf(TEXT("the refusal names the dispatcher (got: %s)"), *Error), Error.Contains(TEXT("OnScored")) && Error.Contains(TEXT("dispatcher")));
			TestTrue(FString::Printf(TEXT("and points at SetDispatcherSignature (got: %s)"), *Error), Error.Contains(TEXT("SetDispatcherSignature")));
			const TOptional<FEdGraphPinType> Type = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("OnScored"));
			TestTrue(TEXT("still a dispatcher"), Type.IsSet() && Type->PinCategory == UEdGraphSchema_K2::PC_MCDelegate);
		});

		It(TEXT("RefusesUnhashableSetOrMapKey"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ChangeVariableTypeUnhashable"));
			ExpectTerminalType(TEXT("added"), AddedVariableType(Blueprint, TEXT("Score"), TEXT("Integer")), UEdGraphSchema_K2::PC_Int, nullptr);
			const TPair<const TCHAR*, const TCHAR*> Cases[] = {
				{ TEXT("Set of Boolean"), TEXT("Boolean") },
				{ TEXT("Map of Text to Integer"), TEXT("Text") },
			};
			for (const TPair<const TCHAR*, const TCHAR*>& Case : Cases)
			{
				const FString TypeText = Case.Key;
				const FString Error = CaptureError([Blueprint, &TypeText]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TypeText); });
				TestTrue(FString::Printf(TEXT("%s: the refusal names %s and hashing (got: %s)"), Case.Key, Case.Value, *Error),
					Error.Contains(Case.Value) && Error.Contains(TEXT("hash")));
				ExpectTerminalType(FString::Printf(TEXT("%s: unchanged"), Case.Key), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score")), UEdGraphSchema_K2::PC_Int, nullptr);
				const FString AddError = CaptureError([Blueprint, &TypeText]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Added"), TypeText, {}); });
				TestTrue(FString::Printf(TEXT("%s: AddVariable refuses too (got: %s)"), Case.Key, *AddError), AddError.Contains(TEXT("hash")));
				TestFalse(FString::Printf(TEXT("%s: AddVariable adds nothing"), Case.Key), HasVariable(Blueprint, TEXT("Added")));
			}
			UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TEXT("Set of Name"));
			const TOptional<FEdGraphPinType> SetType = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score"));
			TestTrue(TEXT("a hashable set is still accepted"), SetType.IsSet() && SetType->IsSet() && SetType->PinCategory == UEdGraphSchema_K2::PC_Name);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("compiles"), Blueprint->Status, BS_UpToDate);
		});

		It(TEXT("RefusesNonInterfaceAsInterface"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("ChangeVariableTypeInterface"));
			ExpectTerminalType(TEXT("added"), AddedVariableType(Blueprint, TEXT("Score"), TEXT("Integer")), UEdGraphSchema_K2::PC_Int, nullptr);
			// The interface word is taken from a real interface's spelling, then put after a class that is not an interface.
			FEdGraphPinType InterfaceType;
			InterfaceType.PinCategory = UEdGraphSchema_K2::PC_Interface;
			InterfaceType.PinSubCategoryObject = UActorSoundParameterInterface::StaticClass();
			const FString InterfaceText = UBlueprintEditorLibrary::PinTypeToText(InterfaceType);
			const int32 WordStart = InterfaceText.Find(TEXT(" "));
			if (!TestTrue(FString::Printf(TEXT("an interface spells a type and a word (got: %s)"), *InterfaceText), WordStart != INDEX_NONE))
			{
				return;
			}
			const FString TypeText = TEXT("Actor") + InterfaceText.Mid(WordStart);
			const FString Error = CaptureError([Blueprint, &TypeText]() { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Score"), TypeText); });
			TestTrue(FString::Printf(TEXT("the refusal names Actor and interfaces (got: %s)"), *Error), Error.Contains(TEXT("Actor")) && Error.Contains(TEXT("interface")));
			ExpectTerminalType(TEXT("unchanged"), UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, TEXT("Score")), UEdGraphSchema_K2::PC_Int, nullptr);
			const FString AddError = CaptureError([Blueprint, &TypeText]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Added"), TypeText, {}); });
			TestTrue(FString::Printf(TEXT("AddVariable refuses too (got: %s)"), *AddError), AddError.Contains(TEXT("interface")));
			TestFalse(TEXT("AddVariable adds nothing"), HasVariable(Blueprint, TEXT("Added")));
		});
	});

	Describe(TEXT("VariableTools"), [this]()
	{
		It(TEXT("ParameterNamesConsistent"), [this]()
		{
			// Every tool that acts on one named variable takes that name as VariableName.
			TArray<FString> Checked;
			for (TFieldIterator<UFunction> FunctionIt(UBlueprintToolset::StaticClass(), EFieldIterationFlags::None); FunctionIt; ++FunctionIt)
			{
				const UFunction* Function = *FunctionIt;
				const FString FunctionName = Function->GetName();
				const bool bIsTool = Function->HasMetaData(TEXT("AICallable")) || Function->HasMetaData(TEXT("PythonCallable"));
				if (!bIsTool || !FunctionName.Contains(TEXT("Variable")) || FunctionName.Contains(TEXT("Variables")))
				{
					continue;
				}
				TArray<FString> ParamNames;
				for (TFieldIterator<FProperty> ParamIt(Function); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm); ++ParamIt)
				{
					if (!ParamIt->HasAnyPropertyFlags(CPF_ReturnParm))
					{
						ParamNames.Add(ParamIt->GetName());
					}
				}
				TestTrue(FString::Printf(TEXT("%s takes VariableName (params: %s)"), *FunctionName, *FString::Join(ParamNames, TEXT(", "))),
					ParamNames.Contains(TEXT("VariableName")));
				TestFalse(FString::Printf(TEXT("%s has no bare Name param"), *FunctionName), ParamNames.Contains(TEXT("Name")));
				Checked.Add(FunctionName);
			}
			for (const TCHAR* Expected : { TEXT("AddVariable"), TEXT("AddStructVariable"), TEXT("AddObjectVariable"), TEXT("RemoveVariable"), TEXT("SetVariableCategory"),
				TEXT("ChangeVariableType"), TEXT("RenameVariable"), TEXT("MoveVariable"), TEXT("GetVariableFlags"), TEXT("SetVariableFlags") })
			{
				TestTrue(FString::Printf(TEXT("%s was checked (checked: %s)"), Expected, *FString::Join(Checked, TEXT(", "))), Checked.Contains(Expected));
			}
		});
	});

	// -------------------------------------------------------------------------
	// Variable accessibility
	// -------------------------------------------------------------------------

	Describe(TEXT("BlueprintEditorLibrary accessibility gates"), [this]()
	{
		It(TEXT("class-scoped accessibility verdicts by direction, unset for an unknown name"), [this]()
		{
			UClass* ActorClass = AActor::StaticClass();
			TOptional<bool> R1 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ActorClass, FName(TEXT("CustomTimeDilation")), true);
			TestTrue(TEXT("Writable"), R1.Get(false));
			TOptional<bool> R2 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ActorClass, FName(TEXT("InitialLifeSpan")), false);
			TestTrue(TEXT("Readable"), R2.Get(false));
			TOptional<bool> R3 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ActorClass, FName(TEXT("InitialLifeSpan")), true);
			TestFalse(TEXT("Not writable"), R3.Get(true));
			TOptional<bool> R4 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ActorClass, FName(TEXT("bNetTemporary")), false);
			TestFalse(TEXT("Not readable"), R4.Get(true));
			TOptional<bool> R5 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ACharacter::StaticClass(), FName(TEXT("InitialLifeSpan")), false);
			TestTrue(TEXT("Inherited chain resolves"), R5.Get(false));
			TOptional<bool> R6 = UBlueprintEditorLibrary::CanUserAccessClassVariable(ActorClass, FName(TEXT("NoSuchThing")), false);
			TestFalse(TEXT("Unset for unknown"), R6.IsSet());
		});

		It(TEXT("member-scoped accessibility verdicts by direction, false for an unknown name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("float"), {});
			TestTrue(TEXT("Own readable"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("Health")), false));
			TestTrue(TEXT("Own writable"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("Health")), true));
			TestTrue(TEXT("Inherited readable"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("InitialLifeSpan")), false));
			TestFalse(TEXT("Inherited not writable"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("InitialLifeSpan")), true));
			TestFalse(TEXT("Unexposed not readable"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("bNetTemporary")), false));
			TestFalse(TEXT("Unknown name false"), UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(TEXT("NoSuchThing")), false));
		});
	});

	// -------------------------------------------------------------------------
	// Delegates / Create Event nodes
	// -------------------------------------------------------------------------

	Describe(TEXT("Create Event nodes and delegate binding"), [this]()
	{
		It(TEXT("lists compatible functions, binds, and reads back the bound name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SetTimerbyEvent"), TEXT("Delegate"));
			TArray<FString> Compatible = UBlueprintToolset::ListCompatibleEventFunctions(CreateEventNode);
			TestTrue(TEXT("Includes TearOff"), Compatible.Contains(TEXT("TearOff")));
			TestEqual(TEXT("Unbound initially"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString());
			UBlueprintToolset::SetCreateEventFunction(CreateEventNode, TEXT("TearOff"));
			TestEqual(TEXT("Bound"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString(TEXT("TearOff")));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
		});

		It(TEXT("listing compatible functions on an unconnected Create Event raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* CreateEventNode = UBlueprintToolset::CreateNode(Graph, TEXT("|CreateDelegate"), FIntPoint::ZeroValue);
			const FString Error = CaptureError([&]() { UBlueprintToolset::ListCompatibleEventFunctions(Cast<UK2Node_CreateDelegate>(CreateEventNode)); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("binding an incompatible function name raises"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SetTimerbyEvent"), TEXT("Delegate"));
			const FString Error = CaptureError([&]() { UBlueprintToolset::SetCreateEventFunction(CreateEventNode, TEXT("NotAFunction")); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
		});

		It(TEXT("get_delegate_signature reports each param's passing mode in add_function_param's terms"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			const FString Signature = UBlueprintToolset::GetDelegateSignature(CreateEventNode);
			TestTrue(TEXT("Names param"), Signature.Contains(TEXT("SwapResult")));
			TestTrue(TEXT("pass_by_reference=True"), Signature.Contains(TEXT("pass_by_reference=True")));
			TestTrue(TEXT("is_const=True"), Signature.Contains(TEXT("is_const=True")));
		});

		It(TEXT("a handler authored with pass_by_reference+is_const matches a 'const T&' delegate param; by-value does not"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraph* Handler = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("HandleDeviceSwap"), {});
			FBlueprintFunctionParamOptions Options;
			Options.bPassByReference = true;
			Options.bIsConst = true;
			UBlueprintToolset::AddStructFunctionParam(Handler, TEXT("SwapResult"), FindObject<UScriptStruct>(nullptr, TEXT("/Script/AudioMixer.SwapAudioOutputResult")), true, Options);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Compatible"), UBlueprintToolset::ListCompatibleEventFunctions(CreateEventNode).Contains(TEXT("HandleDeviceSwap")));
			UBlueprintToolset::SetCreateEventFunction(CreateEventNode, TEXT("HandleDeviceSwap"));
			TestEqual(TEXT("Bound"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString(TEXT("HandleDeviceSwap")));
		});

		It(TEXT("a by-value handler cannot match 'const T&', and the error names both signatures"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraph* Handler = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("HandleDeviceSwap"), {});
			UBlueprintToolset::AddStructFunctionParam(
				Handler, TEXT("SwapResult"), FindObject<UScriptStruct>(nullptr, TEXT("/Script/AudioMixer.SwapAudioOutputResult")), true, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestFalse(TEXT("Not compatible"), UBlueprintToolset::ListCompatibleEventFunctions(CreateEventNode).Contains(TEXT("HandleDeviceSwap")));
			const FString Message = CaptureError([&]() { UBlueprintToolset::SetCreateEventFunction(CreateEventNode, TEXT("HandleDeviceSwap")); });
			TestTrue(TEXT("Required signature names pass_by_reference=True"), Message.Contains(TEXT("pass_by_reference=True")));
			TestTrue(TEXT("Recommends AddMatchingDelegateFunction"), Message.Contains(TEXT("AddMatchingDelegateFunction")));
			TestTrue(TEXT("Names the candidate's own signature"), Message.Contains(TEXT("\"HandleDeviceSwap\" has signature:")));
			TestTrue(TEXT("Candidate signature is by-value"), Message.Contains(TEXT("pass_by_reference=False")));
		});

		It(TEXT("a non-const by-reference param is described as an input, not an output"), [this]()
		{
			// Only HasFunctionAnyOutputParameter decides whether a custom event can implement a
			// signature, so a description that called a by-ref-non-const param an output would
			// send the caller to AddMatchingDelegateFunction when the event form would work.
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Handler = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("HandleByRef"), {});
			FBlueprintFunctionParamOptions ByRefOnly;
			ByRefOnly.bPassByReference = true;
			UBlueprintToolset::AddFunctionParam(Handler, TEXT("Value"), TEXT("int"), true, ByRefOnly);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			const FString Described = UBlueprintEditorLibrary::DescribeFunctionInDelegateScope(CreateEventNode, FName(TEXT("HandleByRef")));
			TestTrue(TEXT("Described as input, by reference"), Described.Contains(TEXT("input, pass_by_reference=True, is_const=False")));
			TestFalse(TEXT("Not described as output"), Described.Contains(TEXT("[output]")));
		});

		It(TEXT("AddMatchingDelegateFunction authors a bindable handler and is idempotent"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraph* HandlerGraph = UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, TEXT("HandleDeviceSwap"));
			TestEqual(TEXT("Named"), HandlerGraph->GetName(), FString(TEXT("HandleDeviceSwap")));
			TestEqual(TEXT("Bound"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString(TEXT("HandleDeviceSwap")));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Idempotent"), UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, FString()), HandlerGraph);
		});

		It(TEXT("AddMatchingDelegateFunction generates a name when none is given"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraph* HandlerGraph = UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, FString());
			TestEqual(TEXT("Named to match binding"), HandlerGraph->GetName(), UBlueprintToolset::GetCreateEventFunction(CreateEventNode));
		});

		It(TEXT("AddMatchingDelegateFunction refuses to overwrite a mismatched existing graph"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraph* Taken = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Taken"), {});
			UBlueprintToolset::AddFunctionParam(Taken, TEXT("Unrelated"), TEXT("int"), true, {});
			const FString Message = CaptureError([&]() { UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, TEXT("Taken")); });
			TestTrue(TEXT("Already exists"), Message.Contains(TEXT("already exists")));
			TestFalse(TEXT("Does not recommend itself"), Message.Contains(TEXT("call AddMatchingDelegateFunction")));
		});

		It(TEXT("AddMatchingDelegateFunction requires OutputDelegate connected"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* CreateEventNode = PlaceNode(Graph, TEXT("|CreateDelegate"), FIntPoint::ZeroValue);
			const FString Message = CaptureError([&]() { UBlueprintToolset::AddMatchingDelegateFunction(Cast<UK2Node_CreateDelegate>(CreateEventNode), FString()); });
			TestTrue(TEXT("Mentions OutputDelegate"), Message.Contains(TEXT("OutputDelegate")));
		});

		It(TEXT("AddMatchingDelegateEvent authors a bindable custom event and is idempotent"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraphNode* EventNode = UBlueprintToolset::AddMatchingDelegateEvent(CreateEventNode, TEXT("HandleDeviceSwapEvt"));
			TestEqual(TEXT("Bound"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString(TEXT("HandleDeviceSwapEvt")));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestEqual(TEXT("Idempotent"), UBlueprintToolset::AddMatchingDelegateEvent(CreateEventNode, FString()), EventNode);
		});

		It(TEXT("AddMatchingDelegateEvent rejects a signature with output params"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("AddDisplayDelegate"), TEXT("Delegate"));
			const FString Signature = UBlueprintToolset::GetDelegateSignature(CreateEventNode);
			TestTrue(TEXT("Has output"), Signature.Contains(TEXT("[output]")));
			const FString Message = CaptureError([&]() { UBlueprintToolset::AddMatchingDelegateEvent(CreateEventNode, FString()); });
			TestTrue(TEXT("Recommends the function form"), Message.Contains(TEXT("AddMatchingDelegateFunction")));
			UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, TEXT("HandleDisplay"));
			TestEqual(TEXT("Bound to HandleDisplay"), UBlueprintToolset::GetCreateEventFunction(CreateEventNode), FString(TEXT("HandleDisplay")));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Now compatible"), UBlueprintToolset::ListCompatibleEventFunctions(CreateEventNode).Contains(TEXT("HandleDisplay")));
		});

		It(TEXT("AddMatchingDelegateEvent will not rewrite an uncompiled event of the same name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UEdGraphNode* Existing = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Occupied"), FIntPoint(0, -600));
			const FString Error = CaptureError([&]() { UBlueprintToolset::AddMatchingDelegateEvent(CreateEventNode, TEXT("Occupied")); });
			TestFalse(TEXT("Raises"), Error.IsEmpty());
			TestNull(TEXT("Library refuses too"), UBlueprintEditorLibrary::CreateMatchingEventForDelegate(CreateEventNode, FName(TEXT("Occupied"))));
		});

		It(TEXT("AddMatchingDelegateFunction rejects a node scoped to a foreign class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraph* Graph = EventGraph(Blueprint);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(Graph, TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("OtherActor"), AActor::StaticClass(), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UEdGraphNode* Getter = PlaceNode(Graph, TEXT("self.OtherActor"), FIntPoint(-400, 0));
			const FBlueprintPinInfo ActorPin = FindPin(NodeInfo(Getter), TEXT("OtherActor"), false);
			const FBlueprintPinInfo SelfPin = FindPin(NodeInfo(CreateEventNode), TEXT("self"), true);
			Connect(ActorPin.PinId, SelfPin.PinId);
			const FString Message = CaptureError([&]() { UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, TEXT("HandleForeign")); });
			TestTrue(TEXT("Mentions self pin"), Message.Contains(TEXT("self pin")));
		});
	});

	Describe(TEXT("GetEventReplication/SetEventReplication"), [this]()
	{
		It(TEXT("a custom event's replication and reliability round-trip and reach the compiled function"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraphNode* Event = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Explode"), {});
			const FBlueprintEventReplicationInfo Default = UBlueprintToolset::GetEventReplication(Event);
			TestEqual(TEXT("Not replicated by default"), Default.Replication, EBlueprintEventReplication::NotReplicated);
			TestFalse(TEXT("Not reliable by default"), Default.bReliable);
			const TPair<EBlueprintEventReplication, EFunctionFlags> Cases[] = {
				{ EBlueprintEventReplication::Multicast, FUNC_NetMulticast },
				{ EBlueprintEventReplication::RunOnServer, FUNC_NetServer },
				{ EBlueprintEventReplication::RunOnOwningClient, FUNC_NetClient } };
			for (const TPair<EBlueprintEventReplication, EFunctionFlags>& Case : Cases)
			{
				UBlueprintToolset::SetEventReplication(Event, Case.Key, true);
				const FBlueprintEventReplicationInfo Info = UBlueprintToolset::GetEventReplication(Event);
				TestEqual(TEXT("Replication reads back"), Info.Replication, Case.Key);
				TestTrue(TEXT("Reliable reads back"), Info.bReliable);
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				const UFunction* Function = Blueprint->GeneratedClass->FindFunctionByName(TEXT("Explode"));
				TestTrue(TEXT("Compiled function has the net flags"), Function && Function->HasAllFunctionFlags(FUNC_Net | FUNC_NetReliable | Case.Value));
			}
			UBlueprintToolset::SetEventReplication(Event, EBlueprintEventReplication::NotReplicated, false);
			const FBlueprintEventReplicationInfo Off = UBlueprintToolset::GetEventReplication(Event);
			TestEqual(TEXT("Back to not replicated"), Off.Replication, EBlueprintEventReplication::NotReplicated);
			TestFalse(TEXT("No longer reliable"), Off.bReliable);
		});

		It(TEXT("SetEventReplication refuses a reliable event that is not replicated and an event that is not custom"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraphNode* Event = UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Explode"), {});
			FString Error = CaptureError([Event]() { UBlueprintToolset::SetEventReplication(Event, EBlueprintEventReplication::NotReplicated, true); });
			TestTrue(TEXT("Reliable without replication is refused"), Error.Contains(TEXT("cannot be reliable without being replicated")));
			UEdGraphNode* BeginPlay = UBlueprintToolset::AddEvent(Blueprint, TEXT("ReceiveBeginPlay"), {});
			Error = CaptureError([BeginPlay]() { UBlueprintToolset::SetEventReplication(BeginPlay, EBlueprintEventReplication::Multicast, false); });
			TestTrue(TEXT("An inherited event is refused, pointing at custom events"), Error.Contains(TEXT("only custom events can be replicated")));
		});
	});

	Describe(TEXT("RenameGraph/RenameDispatcher"), [this]()
	{
		It(TEXT("RenameGraph renames a function and a macro; calls in this and other loaded Blueprints follow"), [this]()
		{
			UBlueprint* Owner = CreateActorBlueprint(TEXT("GraphOwner"));
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Owner, TEXT("Compute"), {});
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Owner, TEXT("Repeat"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Owner, Macro, /*bIsUserCreated*/ true, nullptr);
			UBlueprintToolset::CompileBlueprint(Owner, false);
			UK2Node_CallFunction* SelfCall = SpawnNode<UK2Node_CallFunction>(EventGraph(Owner),
				[](UK2Node_CallFunction* Node) { Node->FunctionReference.SetSelfMember(TEXT("Compute")); });
			UBlueprint* Caller = CreateActorBlueprint(TEXT("GraphCaller"));
			UClass* OwnerClass = Owner->GeneratedClass;
			UK2Node_CallFunction* ExternalCall = SpawnNode<UK2Node_CallFunction>(EventGraph(Caller),
				[OwnerClass](UK2Node_CallFunction* Node) { Node->FunctionReference.SetExternalMember(TEXT("Compute"), OwnerClass); });
			UBlueprintToolset::CompileBlueprint(Caller, false);

			TestEqual(TEXT("Function renames without raising"), CaptureError([Function]() { UBlueprintToolset::RenameGraph(Function, TEXT("Evaluate")); }), FString());
			TestEqual(TEXT("Macro renames without raising"), CaptureError([Macro]() { UBlueprintToolset::RenameGraph(Macro, TEXT("RepeatTwice")); }), FString());
			TestTrue(TEXT("Function graph renamed"), HasGraph(Owner, TEXT("Evaluate")));
			TestTrue(TEXT("Macro graph renamed"), HasGraph(Owner, TEXT("RepeatTwice")));
			TestEqual(TEXT("Self call follows"), SelfCall->FunctionReference.GetMemberName(), FName(TEXT("Evaluate")));
			TestEqual(TEXT("Other Blueprint's call follows"), ExternalCall->FunctionReference.GetMemberName(), FName(TEXT("Evaluate")));
			TestEqual(TEXT("Owner compiles"), CaptureError([Owner]() { UBlueprintToolset::CompileBlueprint(Owner, false); }), FString());
			TestEqual(TEXT("Caller compiles"), CaptureError([Caller]() { UBlueprintToolset::CompileBlueprint(Caller, false); }), FString());
		});

		It(TEXT("RenameGraph refuses a taken name, a dispatcher graph and an interface graph, naming what to do"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Compute"), {});
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Taken"), {});
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDone"));
			UBlueprint* Interface = CreateInterfaceBlueprint(TEXT("RenameRefusal"));
			UEdGraph* InterfaceFunction = UBlueprintToolset::AddFunctionGraph(Interface, TEXT("GetValue"), {});
			UBlueprintToolset::AddFunctionParam(InterfaceFunction, TEXT("Value"), TEXT("int"), false, {});
			UBlueprintToolset::CompileBlueprint(Interface, false);
			UBlueprintToolset::AddInterface(Blueprint, Interface->GeneratedClass);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			FString Error = CaptureError([Function]() { UBlueprintToolset::RenameGraph(Function, TEXT("Taken")); });
			TestTrue(TEXT("A taken name is refused"), Error.Contains(TEXT("\"Taken\" is already used")));
			TestTrue(TEXT("The graph keeps its name"), HasGraph(Blueprint, TEXT("Compute")));
			Error = CaptureError([Dispatcher]() { UBlueprintToolset::RenameGraph(Dispatcher, TEXT("OnFinished")); });
			TestTrue(TEXT("A dispatcher graph points at RenameDispatcher"), Error.Contains(TEXT("RenameDispatcher")));
			UEdGraph* Implemented = UBlueprintToolset::GetGraph(Blueprint, TEXT("GetValue"));
			Error = CaptureError([Implemented]() { UBlueprintToolset::RenameGraph(Implemented, TEXT("Fetch")); });
			TestTrue(TEXT("An interface graph names its interface"), Error.Contains(Interface->GeneratedClass->GetName()));
			TestTrue(TEXT("The interface graph keeps its name"), HasGraph(Blueprint, TEXT("GetValue")));
		});

		It(TEXT("RenameDispatcher renames a dispatcher; its nodes in this and other loaded Blueprints follow"), [this]()
		{
			UBlueprint* Owner = CreateActorBlueprint(TEXT("DispatcherOwner"));
			UBlueprintToolset::AddEventDispatcher(Owner, TEXT("OnDied"));
			UBlueprintToolset::CompileBlueprint(Owner, false);
			UK2Node_CallDelegate* Call = SpawnNode<UK2Node_CallDelegate>(EventGraph(Owner),
				[](UK2Node_CallDelegate* Node) { Node->DelegateReference.SetSelfMember(TEXT("OnDied")); });
			UBlueprint* Listener = CreateActorBlueprint(TEXT("DispatcherListener"));
			UClass* OwnerClass = Owner->GeneratedClass;
			UK2Node_AddDelegate* Bind = SpawnNode<UK2Node_AddDelegate>(EventGraph(Listener),
				[OwnerClass](UK2Node_AddDelegate* Node) { Node->DelegateReference.SetExternalMember(TEXT("OnDied"), OwnerClass); });
			UBlueprintToolset::CompileBlueprint(Listener, false);

			TestEqual(TEXT("Renames without raising"), CaptureError([Owner]() { UBlueprintToolset::RenameDispatcher(Owner, TEXT("OnDied"), TEXT("OnDefeated")); }), FString());
			TestTrue(TEXT("Signature graph renamed"), HasGraph(Owner, TEXT("OnDefeated")));
			TestTrue(TEXT("Dispatcher listed under the new name"), UBlueprintEditorLibrary::ListEventDispatchers(Owner).Contains(FName(TEXT("OnDefeated"))));
			TestEqual(TEXT("Call follows"), Call->DelegateReference.GetMemberName(), FName(TEXT("OnDefeated")));
			TestEqual(TEXT("Other Blueprint's bind follows"), Bind->DelegateReference.GetMemberName(), FName(TEXT("OnDefeated")));
			TestEqual(TEXT("Owner compiles"), CaptureError([Owner]() { UBlueprintToolset::CompileBlueprint(Owner, false); }), FString());
			TestEqual(TEXT("Listener compiles"), CaptureError([Listener]() { UBlueprintToolset::CompileBlueprint(Listener, false); }), FString());
		});

		It(TEXT("RenameVariable on a dispatcher renames it as RenameDispatcher does; its nodes in other loaded Blueprints follow"), [this]()
		{
			UBlueprint* Owner = CreateActorBlueprint(TEXT("DispatcherVariableOwner"));
			UBlueprintToolset::AddEventDispatcher(Owner, TEXT("OnDied"));
			UBlueprintToolset::CompileBlueprint(Owner, false);
			UK2Node_CallDelegate* Call = SpawnNode<UK2Node_CallDelegate>(EventGraph(Owner),
				[](UK2Node_CallDelegate* Node) { Node->DelegateReference.SetSelfMember(TEXT("OnDied")); });
			UBlueprint* Listener = CreateActorBlueprint(TEXT("DispatcherVariableListener"));
			UClass* OwnerClass = Owner->GeneratedClass;
			UK2Node_AddDelegate* Bind = SpawnNode<UK2Node_AddDelegate>(EventGraph(Listener),
				[OwnerClass](UK2Node_AddDelegate* Node) { Node->DelegateReference.SetExternalMember(TEXT("OnDied"), OwnerClass); });
			UBlueprintToolset::CompileBlueprint(Listener, false);

			TestEqual(TEXT("Renames without raising"), CaptureError([Owner]() { UBlueprintToolset::RenameVariable(Owner, TEXT("OnDied"), TEXT("OnDefeated")); }), FString());
			TestTrue(TEXT("Dispatcher listed under the new name"), UBlueprintEditorLibrary::ListEventDispatchers(Owner).Contains(FName(TEXT("OnDefeated"))));
			TestEqual(TEXT("Call follows"), Call->DelegateReference.GetMemberName(), FName(TEXT("OnDefeated")));
			TestEqual(TEXT("Other Blueprint's bind follows"), Bind->DelegateReference.GetMemberName(), FName(TEXT("OnDefeated")));
			TestEqual(TEXT("Owner compiles"), CaptureError([Owner]() { UBlueprintToolset::CompileBlueprint(Owner, false); }), FString());
			TestEqual(TEXT("Listener compiles"), CaptureError([Listener]() { UBlueprintToolset::CompileBlueprint(Listener, false); }), FString());
		});
		It(TEXT("RenameDispatcher refuses a missing dispatcher and a taken name"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDied"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FString Error = CaptureError([Blueprint]() { UBlueprintToolset::RenameDispatcher(Blueprint, TEXT("Health"), TEXT("OnHealth")); });
			TestTrue(TEXT("A variable is not a dispatcher"), Error.Contains(TEXT("Event dispatcher \"Health\" not found")));
			Error = CaptureError([Blueprint]() { UBlueprintToolset::RenameDispatcher(Blueprint, TEXT("OnDied"), TEXT("Health")); });
			TestTrue(TEXT("A taken name is refused"), Error.Contains(TEXT("\"Health\" is already used")));
			TestTrue(TEXT("The dispatcher keeps its name"), UBlueprintEditorLibrary::ListEventDispatchers(Blueprint).Contains(FName(TEXT("OnDied"))));
		});
	});

	Describe(TEXT("ClassSettings/AddEventGraph/MoveVariable"), [this]()
	{
		It(TEXT("GetClassSettings/SetClassSettings round-trip every field and reach the compiled class"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FBlueprintClassSettings Defaults = UBlueprintToolset::GetClassSettings(Blueprint);
			TestFalse(TEXT("Not abstract by default"), Defaults.bAbstract.Get(true));
			TestEqual(TEXT("Default compile mode"), Defaults.CompileMode.Get(EBlueprintClassCompileMode::FinalRelease), EBlueprintClassCompileMode::Default);

			FBlueprintClassSettings Settings;
			Settings.DisplayName = FString(TEXT("Shown Name"));
			Settings.Description = FString(TEXT("A described class"));
			Settings.Category = FString(TEXT("Tools|Testing"));
			Settings.Namespace = FString(TEXT("Testing.Settings"));
			Settings.HideCategories = TArray<FString>{ TEXT("Rendering"), TEXT("Physics") };
			Settings.ImportedNamespaces = TArray<FString>{ TEXT("Testing.Imported") };
			Settings.bAbstract = true;
			Settings.bDeprecated = true;
			Settings.CompileMode = EBlueprintClassCompileMode::Development;
			TestEqual(TEXT("Sets without raising"), CaptureError([Blueprint, Settings]() { UBlueprintToolset::SetClassSettings(Blueprint, Settings); }), FString());
			const FBlueprintClassSettings Read = UBlueprintToolset::GetClassSettings(Blueprint);
			TestEqual(TEXT("Display name"), Read.DisplayName.Get(FString()), FString(TEXT("Shown Name")));
			TestEqual(TEXT("Description"), Read.Description.Get(FString()), FString(TEXT("A described class")));
			TestEqual(TEXT("Category"), Read.Category.Get(FString()), FString(TEXT("Tools|Testing")));
			TestEqual(TEXT("Namespace"), Read.Namespace.Get(FString()), FString(TEXT("Testing.Settings")));
			TestTrue(TEXT("Hide categories"), Read.HideCategories.Get({}) == TArray<FString>{ TEXT("Rendering"), TEXT("Physics") });
			TestTrue(TEXT("Imported namespaces"), Read.ImportedNamespaces.Get({}) == TArray<FString>{ TEXT("Testing.Imported") });
			TestTrue(TEXT("Abstract"), Read.bAbstract.Get(false));
			TestTrue(TEXT("Deprecated"), Read.bDeprecated.Get(false));
			TestEqual(TEXT("Compile mode"), Read.CompileMode.Get(EBlueprintClassCompileMode::Default), EBlueprintClassCompileMode::Development);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			TestTrue(TEXT("Compiled class is abstract and deprecated"), Blueprint->GeneratedClass->HasAllClassFlags(CLASS_Abstract | CLASS_Deprecated));

			FBlueprintClassSettings Partial;
			Partial.bAbstract = false;
			Partial.HideCategories = TArray<FString>();
			UBlueprintToolset::SetClassSettings(Blueprint, Partial);
			const FBlueprintClassSettings After = UBlueprintToolset::GetClassSettings(Blueprint);
			TestFalse(TEXT("Abstract turned off"), After.bAbstract.Get(true));
			TestTrue(TEXT("Hide categories cleared"), After.HideCategories.Get({ TEXT("x") }).IsEmpty());
			TestEqual(TEXT("Unset fields keep their value"), After.DisplayName.Get(FString()), FString(TEXT("Shown Name")));
		});

		It(TEXT("AddEventGraph adds a page, idempotently; RenameGraph and RemoveFunctionGraph rename and remove it"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Page = UBlueprintToolset::AddEventGraph(Blueprint, TEXT("Combat"));
			if (!TestNotNull(TEXT("Page added"), Page))
			{
				return;
			}
			TestTrue(TEXT("Page is an event graph page"), Blueprint->UbergraphPages.Contains(Page));
			TestTrue(TEXT("Adding again returns the page"), UBlueprintToolset::AddEventGraph(Blueprint, TEXT("Combat")) == Page);
			TestNotNull(TEXT("Events can be placed on the page"), PlaceNode(Page, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue));
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Taken"), {});
			FString Error = CaptureError([Blueprint]() { UBlueprintToolset::AddEventGraph(Blueprint, TEXT("Taken")); });
			TestTrue(TEXT("A taken name is refused"), Error.Contains(TEXT("\"Taken\" is already used")));

			TestEqual(TEXT("Page renames without raising"), CaptureError([Page]() { UBlueprintToolset::RenameGraph(Page, TEXT("Fighting")); }), FString());
			TestTrue(TEXT("Page renamed"), HasGraph(Blueprint, TEXT("Fighting")));
			TestEqual(TEXT("Page removes without raising"), CaptureError([Blueprint]() { UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("Fighting")); }), FString());
			TestFalse(TEXT("Page removed"), HasGraph(Blueprint, TEXT("Fighting")));
			Error = CaptureError([Blueprint]() { UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("EventGraph")); });
			TestTrue(TEXT("The first page cannot be removed"), Error.Contains(TEXT("cannot be removed")));
			TestTrue(TEXT("The first page stays"), HasGraph(Blueprint, TEXT("EventGraph")));
			TestEqual(TEXT("Compiles"), CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); }), FString());
		});

		It(TEXT("RenameGraph renames an event graph page without renaming a child Blueprint's function of the same name"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("PageParent"));
			UEdGraph* Page = UBlueprintToolset::AddEventGraph(Parent, TEXT("Combat"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("PageChild"), Parent->GeneratedClass);
			UEdGraph* ChildFunction = UBlueprintToolset::AddFunctionGraph(Child, TEXT("Combat"), {});
			UBlueprintToolset::CompileBlueprint(Child, false);
			UK2Node_CallFunction* ChildCall = Cast<UK2Node_CallFunction>(PlaceNode(EventGraph(Child), TEXT("self.Combat"), FIntPoint(0, 300)));
			if (!TestNotNull(TEXT("Page added"), Page)
				|| !TestNotNull(TEXT("Child function"), ChildFunction)
				|| !TestEqual(TEXT("The child has its own Combat function"), ChildFunction->GetName(), FString(TEXT("Combat")))
				|| !TestNotNull(TEXT("Child call"), ChildCall))
			{
				return;
			}

			TestEqual(TEXT("Page renames without raising"), CaptureError([Page]() { UBlueprintToolset::RenameGraph(Page, TEXT("Fighting")); }), FString());
			TestTrue(TEXT("Page renamed"), HasGraph(Parent, TEXT("Fighting")));
			TestEqual(TEXT("The child's function keeps its name"), ChildFunction->GetName(), FString(TEXT("Combat")));
			TestEqual(TEXT("The child's call keeps its target"), ChildCall->FunctionReference.GetMemberName(), FName(TEXT("Combat")));
			TestEqual(TEXT("The parent compiles"), CaptureError([Parent]() { UBlueprintToolset::CompileBlueprint(Parent, false); }), FString());
			TestEqual(TEXT("The child compiles"), CaptureError([Child]() { UBlueprintToolset::CompileBlueprint(Child, false); }), FString());
		});
		It(TEXT("RemoveFunctionGraph removes a macro"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("Repeat"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Blueprint, Macro, /*bIsUserCreated*/ true, nullptr);
			TestEqual(TEXT("Removes without raising"), CaptureError([Blueprint]() { UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("Repeat")); }), FString());
			TestFalse(TEXT("Macro removed"), HasGraph(Blueprint, TEXT("Repeat")));
		});

		It(TEXT("MoveVariable reorders member variables, skipping dispatchers, and refuses an index out of range"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("First"), TEXT("int"), {});
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnChanged"));
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Second"), TEXT("int"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Third"), TEXT("int"), {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const auto Order = [Blueprint]()
			{
				TArray<FString> Names;
				for (const FBlueprintVariableInfo& Info : UBlueprintToolset::ListVariables(Blueprint, {}))
				{
					Names.Add(Info.Name);
				}
				return FString::Join(Names, TEXT(","));
			};
			UBlueprintToolset::MoveVariable(Blueprint, TEXT("Third"), 0);
			TestEqual(TEXT("Moved to the front"), Order(), FString(TEXT("Third,First,Second")));
			UBlueprintToolset::MoveVariable(Blueprint, TEXT("Third"), 2);
			TestEqual(TEXT("Moved to the end"), Order(), FString(TEXT("First,Second,Third")));
			UBlueprintToolset::MoveVariable(Blueprint, TEXT("First"), 1);
			TestEqual(TEXT("Moved one place down"), Order(), FString(TEXT("Second,First,Third")));
			const FString Error = CaptureError([Blueprint]() { UBlueprintToolset::MoveVariable(Blueprint, TEXT("First"), 3); });
			TestTrue(TEXT("An index out of range is refused"), Error.Contains(TEXT("pass 0 to 2")));
			TestTrue(TEXT("The dispatcher stays"), UBlueprintEditorLibrary::ListEventDispatchers(Blueprint).Contains(FName(TEXT("OnChanged"))));
			TestEqual(TEXT("Compiles"), CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); }), FString());
		});

		It(TEXT("MoveVariableToParent moves a variable to the parent Blueprint with its default, and the child keeps using it"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("Parent"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("Child"), Parent->GeneratedClass);
			FBlueprintAddVariableOptions Options;
			Options.DefaultValue = TEXT("5");
			UBlueprintToolset::AddVariable(Child, TEXT("Health"), TEXT("int"), Options);
			UBlueprintToolset::CompileBlueprint(Child, false);
			UEdGraphNode* Getter = PlaceNode(EventGraph(Child), TEXT("self.Health"), FIntPoint(0, 300));
			UEdGraphNode* Print = PlaceNode(EventGraph(Child), TEXT("KismetSystemLibrary.PrintString"), FIntPoint(600, 300));
			UEdGraphNode* ToText = PlaceNode(EventGraph(Child), TEXT("KismetStringLibrary.Conv_IntToString"), FIntPoint(300, 300));
			if (!TestNotNull(TEXT("Getter"), Getter) || !TestNotNull(TEXT("Print"), Print) || !TestNotNull(TEXT("Conversion"), ToText))
			{
				return;
			}
			Connect(FindPin(NodeInfo(Getter), TEXT("Health"), false).PinId, FindPin(NodeInfo(ToText), TEXT("InInt"), true).PinId);
			Connect(FindPin(NodeInfo(ToText), TEXT("ReturnValue"), false).PinId, FindPin(NodeInfo(Print), TEXT("InString"), true).PinId);
			UBlueprintToolset::CompileBlueprint(Child, false);

			UBlueprintToolset::MoveVariableToParent(Child, TEXT("Health"));
			const int32 ParentIndex = FBlueprintEditorUtils::FindNewVariableIndex(Parent, TEXT("Health"));
			if (!TestTrue(TEXT("The parent declares the variable"), ParentIndex != INDEX_NONE))
			{
				return;
			}
			TestEqual(TEXT("The child no longer declares it"), FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("Health")), INDEX_NONE);
			TestEqual(TEXT("The default travels with it"), Parent->NewVariables[ParentIndex].DefaultValue, FString(TEXT("5")));
			TestEqual(TEXT("The parent compiles"), CaptureError([Parent]() { UBlueprintToolset::CompileBlueprint(Parent, false); }), FString());
			TestEqual(TEXT("The child compiles"), CaptureError([Child]() { UBlueprintToolset::CompileBlueprint(Child, false); }), FString());
			TestEqual(TEXT("The child is up to date"), static_cast<int32>(Child->Status), static_cast<int32>(BS_UpToDate));
			const UEdGraphPin* Value = Cast<UK2Node>(Getter)->FindPin(TEXT("Health"), EGPD_Output);
			TestTrue(TEXT("The child's getter still feeds the print"), Value && Value->LinkedTo.Num() == 1);

			FString Error = CaptureError([Child]() { UBlueprintToolset::MoveVariableToParent(Child, TEXT("Health")); });
			TestTrue(FString::Printf(TEXT("An inherited variable is refused, naming it (got: %s)"), *Error), Error.Contains(TEXT("\"Health\" is not a member variable declared by")));
			UBlueprintToolset::AddVariable(Parent, TEXT("Armor"), TEXT("int"), {});
			Error = CaptureError([Parent]() { UBlueprintToolset::MoveVariableToParent(Parent, TEXT("Armor")); });
			TestTrue(TEXT("A native parent is refused, saying what to do"), Error.Contains(TEXT("is not a Blueprint")) && Error.Contains(TEXT("SetParent")));
		});

		It(TEXT("MoveVariableToParent refuses an event dispatcher, which keeps its signature graph in the child"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("DispatcherParent"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("DispatcherChild"), Parent->GeneratedClass);
			UBlueprintToolset::AddEventDispatcher(Child, TEXT("OnHit"));
			UBlueprintToolset::CompileBlueprint(Child, false);
			const int32 Before = FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("OnHit"));
			const FString Error = CaptureError([Child]() { UBlueprintToolset::MoveVariableToParent(Child, TEXT("OnHit")); });
			TestTrue(FString::Printf(TEXT("Refused, naming the dispatcher (got: %s)"), *Error), Error.Contains(TEXT("\"OnHit\"")) && Error.Contains(TEXT("event dispatcher")));
			TestTrue(TEXT("The child still declares it"), Before != INDEX_NONE && FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("OnHit")) == Before);
			TestEqual(TEXT("The parent does not"), FBlueprintEditorUtils::FindNewVariableIndex(Parent, TEXT("OnHit")), INDEX_NONE);
			TestTrue(TEXT("The signature graph stays"), Child->DelegateSignatureGraphs.ContainsByPredicate([](const UEdGraph* Graph) { return Graph && Graph->GetFName() == TEXT("OnHit"); }));
		});

		It(TEXT("MoveVariableToParent refuses a private variable the child still references"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("PrivateParent"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("PrivateChild"), Parent->GeneratedClass);
			UBlueprintToolset::AddVariable(Child, TEXT("Secret"), TEXT("int"), {});
			FBlueprintVariableFlags Flags;
			Flags.bPrivate = true;
			UBlueprintToolset::SetVariableFlags(Child, TEXT("Secret"), Flags);
			UBlueprintToolset::CompileBlueprint(Child, false);
			if (!TestNotNull(TEXT("Getter"), PlaceNode(EventGraph(Child), TEXT("self.Secret"), FIntPoint(0, 300))))
			{
				return;
			}
			const FString Error = CaptureError([Child]() { UBlueprintToolset::MoveVariableToParent(Child, TEXT("Secret")); });
			TestTrue(FString::Printf(TEXT("Refused, saying it is private and still used (got: %s)"), *Error), Error.Contains(TEXT("\"Secret\"")) && Error.Contains(TEXT("private")));
			TestTrue(TEXT("The child still declares it"), FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("Secret")) != INDEX_NONE);
			TestEqual(TEXT("The parent does not"), FBlueprintEditorUtils::FindNewVariableIndex(Parent, TEXT("Secret")), INDEX_NONE);
			TestTrue(TEXT("It stays private"), UBlueprintToolset::GetVariableFlags(Child, TEXT("Secret")).bPrivate.Get(false));
		});

		It(TEXT("MoveVariableToParent refuses a replicated variable whose RepNotify function only the child has"), [this]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("RepParent"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("RepChild"), Parent->GeneratedClass);
			UBlueprintToolset::AddVariable(Child, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::SetVariableReplication(Child, TEXT("Health"), EBlueprintVariableReplication::RepNotify);
			UBlueprintToolset::CompileBlueprint(Child, false);
			const int32 Index = FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("Health"));
			if (!TestTrue(TEXT("The child declares it"), Index != INDEX_NONE) || !TestTrue(TEXT("with a RepNotify function"), Child->NewVariables[Index].RepNotifyFunc != NAME_None))
			{
				return;
			}
			const FString RepNotify = Child->NewVariables[Index].RepNotifyFunc.ToString();
			const FString Error = CaptureError([Child]() { UBlueprintToolset::MoveVariableToParent(Child, TEXT("Health")); });
			TestTrue(FString::Printf(TEXT("Refused, naming the RepNotify function (got: %s)"), *Error), Error.Contains(TEXT("\"Health\"")) && Error.Contains(RepNotify));
			TestTrue(TEXT("The child still declares it"), FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("Health")) != INDEX_NONE);
			TestEqual(TEXT("The parent does not"), FBlueprintEditorUtils::FindNewVariableIndex(Parent, TEXT("Health")), INDEX_NONE);
			TestEqual(TEXT("It stays RepNotify"), UBlueprintToolset::GetVariableReplication(Child, TEXT("Health")), EBlueprintVariableReplication::RepNotify);
		});

		It(TEXT("MoveCategory lists a category before another, as the My Blueprint panel orders them"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintAddVariableOptions Alpha;
			Alpha.Category = TEXT("Alpha");
			UBlueprintToolset::AddVariable(Blueprint, TEXT("First"), TEXT("int"), Alpha);
			FBlueprintAddVariableOptions Beta;
			Beta.Category = TEXT("Beta|Inner");
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Second"), TEXT("int"), Beta);
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Act"), {});
			FBlueprintFunctionFlags Flags = UBlueprintToolset::GetFunctionFlags(Function);
			Flags.Category = TEXT("Gamma");
			UBlueprintToolset::SetFunctionFlags(Function, Flags);
			const auto Order = [Blueprint]()
			{
				TArray<FString> Names;
				for (const FName Name : Blueprint->CategorySorting)
				{
					if (Name == TEXT("Alpha") || Name == TEXT("Beta") || Name == TEXT("Gamma"))
					{
						Names.Add(Name.ToString());
					}
				}
				return FString::Join(Names, TEXT(","));
			};
			UBlueprintToolset::MoveCategory(Blueprint, TEXT("Gamma"), TEXT("Alpha"));
			TestEqual(TEXT("A function category moves before a variable category"), Order(), FString(TEXT("Gamma,Alpha")));
			UBlueprintToolset::MoveCategory(Blueprint, TEXT("Beta|Inner"), TEXT("Gamma"));
			TestEqual(TEXT("A subcategory moves its root"), Order(), FString(TEXT("Beta,Gamma,Alpha")));
			UBlueprintToolset::MoveCategory(Blueprint, TEXT("Beta"), TEXT("Alpha"));
			TestEqual(TEXT("And moves back down"), Order(), FString(TEXT("Gamma,Beta,Alpha")));
			const FString Error = CaptureError([Blueprint]() { UBlueprintToolset::MoveCategory(Blueprint, TEXT("Delta"), TEXT("Alpha")); });
			TestTrue(TEXT("An unknown category is refused, naming it"), Error.Contains(TEXT("\"Delta\" is not a category")));
			TestTrue(TEXT("and listing the categories"), Error.Contains(TEXT("Alpha")) && Error.Contains(TEXT("Gamma")));
		});

		It(TEXT("MoveGraph lists a function before another, and refuses graphs of another kind"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* A = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("FnA"), {});
			UEdGraph* B = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("FnB"), {});
			UEdGraph* C = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("FnC"), {});
			const auto Order = [Blueprint, A, B, C]()
			{
				TArray<FString> Names;
				for (const UEdGraph* Graph : Blueprint->FunctionGraphs)
				{
					if (Graph == A || Graph == B || Graph == C)
					{
						Names.Add(Graph->GetName());
					}
				}
				return FString::Join(Names, TEXT(","));
			};
			UBlueprintToolset::MoveGraph(C, A);
			TestEqual(TEXT("Moved up before the first"), Order(), FString(TEXT("FnC,FnA,FnB")));
			UBlueprintToolset::MoveGraph(C, B);
			TestEqual(TEXT("Moved down before the last"), Order(), FString(TEXT("FnA,FnC,FnB")));
			UEdGraph* Events = EventGraph(Blueprint);
			FString Error = CaptureError([A, Events]() { UBlueprintToolset::MoveGraph(A, Events); });
			TestTrue(TEXT("An event graph is no place to move before"), Error.Contains(TEXT("is not a function graph")) && Error.Contains(TEXT("FnB")));
			Error = CaptureError([A, Events]() { UBlueprintToolset::MoveGraph(Events, A); });
			TestTrue(TEXT("An event graph has no order to change"), Error.Contains(TEXT("is not a function or macro graph")));
			TestEqual(TEXT("Compiles"), CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); }), FString());
		});
	});

	Describe(TEXT("SetDispatcherSignature"), [this]()
	{
		It(TEXT("copies a function's params into a dispatcher, replacing the ones it had"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Report"), {});
			UBlueprintToolset::AddFunctionParam(Function, TEXT("Amount"), TEXT("int"), true, {});
			UBlueprintToolset::AddFunctionParam(Function, TEXT("Reason"), TEXT("string"), true, {});
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnReport"));
			UBlueprintToolset::AddFunctionParam(Dispatcher, TEXT("Old"), TEXT("bool"), true, {});
			UBlueprintToolset::CompileBlueprint(Blueprint, false);

			TestEqual(TEXT("Copies without raising"), CaptureError([Dispatcher]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, TEXT("Report")); }), FString());
			TArray<FString> Params;
			for (const FBlueprintPinInfo& Pin : UBlueprintToolset::ParamPinInfos(Dispatcher, true))
			{
				Params.Add(Pin.Name + TEXT(":") + Pin.TypeId);
			}
			TestEqual(TEXT("Dispatcher params are the function's"), Params.Num(), 2);
			TestTrue(TEXT("Amount copied"), Params.Num() == 2 && Params[0].StartsWith(TEXT("Amount:")));
			TestTrue(TEXT("Reason copied"), Params.Num() == 2 && Params[1].StartsWith(TEXT("Reason:")));
			TestEqual(TEXT("Compiles"), CaptureError([Blueprint]() { UBlueprintToolset::CompileBlueprint(Blueprint, false); }), FString());
			const UFunction* SignatureFunction = Blueprint->GeneratedClass->FindFunctionByName(*(FString(TEXT("OnReport")) + HEADER_GENERATED_DELEGATE_SIGNATURE_SUFFIX));
			TestTrue(TEXT("Compiled signature has two params"), SignatureFunction && SignatureFunction->NumParms == 2);
		});

		It(TEXT("refuses a function with outputs, a missing function and a graph that is not a dispatcher"), [this]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* WithOutput = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Compute"), {});
			UBlueprintToolset::AddFunctionParam(WithOutput, TEXT("Result"), TEXT("int"), false, {});
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnReport"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FString Error = CaptureError([Dispatcher]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, TEXT("Compute")); });
			TestTrue(TEXT("A function with outputs is refused"), Error.Contains(TEXT("\"Compute\" has outputs")));
			Error = CaptureError([Dispatcher]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, TEXT("Missing")); });
			TestTrue(TEXT("A missing function is named"), Error.Contains(TEXT("\"Missing\" not found")));
			Error = CaptureError([WithOutput]() { UBlueprintToolset::SetDispatcherSignature(WithOutput, TEXT("Compute")); });
			TestTrue(TEXT("A function graph is not a dispatcher"), Error.Contains(TEXT("is not an event dispatcher graph")));
		});
	});

	Describe(TEXT("Undo"), [this]()
	{
		// Each scenario builds its fixture before the transaction buffer is reset, so the tool call is the only
		// change undo can see.
		It(TEXT("EveryMutatingTool"), [this]()
		{
			if (!TestNotNull(TEXT("Editor transaction buffer"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			check(GEditor);
			// Creating an asset and compiling are not undoable edits in the editor either. ApplyInstanceChanges records the
			// editor's own Apply Changes to Blueprint transaction, whose undo does not restore the recompiled class defaults.
			const TSet<FName> NotUndoable = { GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, Create), GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, CreateMacroLibrary),
				GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, CreateFromActor), GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, ApplyInstanceChanges),
				GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, CompileBlueprint) };
			TMap<FName, TFunction<FUndoScenario()>> Scenarios;
			const auto Add = [&Scenarios](FName Tool, TFunction<FUndoScenario()> Make) { Scenarios.Add(Tool, MoveTemp(Make)); };
#define UNDO_TOOL(Name) GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, Name)

			Add(UNDO_TOOL(AddFunctionGraph), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Undone"), {}); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("Undone")); } };
			});
			Add(UNDO_TOOL(AddEvent), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return NodeCountScenario(EventGraph(Blueprint), [Blueprint]() { UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|Undone"), {}); });
			});
			Add(UNDO_TOOL(RemoveFunctionGraph), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Gone"), {});
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::RemoveFunctionGraph(Blueprint, TEXT("Gone")); },
					[this, Blueprint]() { return !HasGraph(Blueprint, TEXT("Gone")); } };
			});
			const auto ParamScenario = [this](TFunction<void(UEdGraph*)> Act, TFunction<bool(UEdGraph*)> HasChange)
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Function"), {});
				UBlueprintToolset::AddFunctionParam(Graph, TEXT("First"), TEXT("int"), true, {});
				UBlueprintToolset::AddFunctionParam(Graph, TEXT("Second"), TEXT("int"), true, {});
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Graph, Act]() { Act(Graph); }, [Graph, HasChange]() { return HasChange(Graph); } };
			};
			Add(UNDO_TOOL(AddFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::AddFunctionParam(Graph, TEXT("Added"), TEXT("int"), true, {}); },
					[](UEdGraph* Graph) { return UBlueprintToolset::ParamNameExists(Graph, TEXT("Added"), true); });
			});
			Add(UNDO_TOOL(AddStructFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::AddStructFunctionParam(Graph, TEXT("Added"), TBaseStructure<FVector>::Get(), true, {}); },
					[](UEdGraph* Graph) { return UBlueprintToolset::ParamNameExists(Graph, TEXT("Added"), true); });
			});
			Add(UNDO_TOOL(AddObjectFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::AddObjectFunctionParam(Graph, TEXT("Added"), AActor::StaticClass(), true, {}); },
					[](UEdGraph* Graph) { return UBlueprintToolset::ParamNameExists(Graph, TEXT("Added"), true); });
			});
			Add(UNDO_TOOL(RemoveFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::RemoveFunctionParam(Graph, TEXT("First"), true); },
					[](UEdGraph* Graph) { return !UBlueprintToolset::ParamNameExists(Graph, TEXT("First"), true); });
			});
			Add(UNDO_TOOL(RenameFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::RenameFunctionParam(Graph, TEXT("First"), TEXT("Renamed"), true); },
					[](UEdGraph* Graph) { return UBlueprintToolset::ParamNameExists(Graph, TEXT("Renamed"), true); });
			});
			Add(UNDO_TOOL(SetFunctionParamType), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::SetFunctionParamType(Graph, TEXT("First"), TEXT("float"), true, {}); },
					[](UEdGraph* Graph)
					{
						const UEdGraphPin* Pin = UBlueprintToolset::FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass())[0]->FindPin(TEXT("First"));
						return Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real;
					});
			});
			Add(UNDO_TOOL(MoveFunctionParam), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { UBlueprintToolset::MoveFunctionParam(Graph, TEXT("Second"), 0, true); },
					[](UEdGraph* Graph) { return UBlueprintToolset::ParamPinInfos(Graph, true)[0].Name == TEXT("Second"); });
			});
			Add(UNDO_TOOL(SetFunctionFlags), [ParamScenario]()
			{
				return ParamScenario([](UEdGraph* Graph) { FBlueprintFunctionFlags Flags; Flags.bIsPure = true; UBlueprintToolset::SetFunctionFlags(Graph, Flags); },
					[](UEdGraph* Graph) { return UBlueprintToolset::GetFunctionFlags(Graph).bIsPure.Get(false); });
			});
			Add(UNDO_TOOL(SetEventReplication), [this]()
			{
				UEdGraphNode* Event = UBlueprintToolset::AddEvent(CreateActorBlueprint(), TEXT("Custom|Explode"), {});
				return FUndoScenario{ [Event]() { UBlueprintToolset::SetEventReplication(Event, EBlueprintEventReplication::Multicast, true); },
					[Event]() { return UBlueprintToolset::GetEventReplication(Event).Replication == EBlueprintEventReplication::Multicast; } };
			});
			Add(UNDO_TOOL(SetCreateEventFunction), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				UK2Node_CreateDelegate* Node = CreateEventBoundToCall(EventGraph(Blueprint), TEXT("SetTimerbyEvent"), TEXT("Delegate"));
				return FUndoScenario{ [Node]() { UBlueprintToolset::SetCreateEventFunction(Node, TEXT("TearOff")); },
					[Node]() { return UBlueprintToolset::GetCreateEventFunction(Node) == TEXT("TearOff"); } };
			});
			Add(UNDO_TOOL(AddMatchingDelegateFunction), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				UK2Node_CreateDelegate* Node = CreateEventBoundToCall(EventGraph(Blueprint), TEXT("SetTimerbyEvent"), TEXT("Delegate"));
				return FUndoScenario{ [Node]() { UBlueprintToolset::AddMatchingDelegateFunction(Node, TEXT("HandleTimer")); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("HandleTimer")); } };
			});
			Add(UNDO_TOOL(AddMatchingDelegateEvent), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				UK2Node_CreateDelegate* Node = CreateEventBoundToCall(EventGraph(Blueprint), TEXT("SetTimerbyEvent"), TEXT("Delegate"));
				return NodeCountScenario(EventGraph(Blueprint), [Node]() { UBlueprintToolset::AddMatchingDelegateEvent(Node, TEXT("HandleTimerEvent")); });
			});
			Add(UNDO_TOOL(AddComponentBoundEvent), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				USphereComponent* Sphere = AddSphereComponent(Blueprint);
				UEdGraph* Graph = EventGraph(Blueprint);
				return NodeCountScenario(Graph, [Sphere, Graph]() { UBlueprintToolset::AddComponentBoundEvent(Sphere, TEXT("OnComponentBeginOverlap"), Graph); });
			});
			Add(UNDO_TOOL(CreateNode), [this]()
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				return NodeCountScenario(Graph, [Graph]() { UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(0, 400)); });
			});
			Add(UNDO_TOOL(AddTimeline), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UEdGraph* Graph = EventGraph(Blueprint);
				const int32 Before = Graph->Nodes.Num();
				return FUndoScenario{ [Blueprint, Graph]() { UBlueprintToolset::AddTimeline(Blueprint, Graph, TEXT("Undone")); },
					[Blueprint, Graph, Before]() { return Graph->Nodes.Num() != Before || Blueprint->FindTimelineTemplateByVariableName(TEXT("Undone")) != nullptr; } };
			});
			Add(UNDO_TOOL(DeleteNode), [this]()
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(0, 400));
				return NodeCountScenario(Graph, [Node]() { UBlueprintToolset::DeleteNode(Node); });
			});
			Add(UNDO_TOOL(AddNodePin), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("|ExecutionSequence"), FIntPoint::ZeroValue);
				const int32 Before = Node->Pins.Num();
				return FUndoScenario{ [Node]() { UBlueprintToolset::AddNodePin(Node); }, [Node, Before]() { return Node->Pins.Num() != Before; } };
			});
			Add(UNDO_TOOL(RemoveNodePin), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("|ExecutionSequence"), FIntPoint::ZeroValue);
				const FBlueprintPinID Added = UBlueprintToolset::AddNodePin(Node);
				const int32 Before = Node->Pins.Num();
				return FUndoScenario{ [Node, Added]() { UBlueprintToolset::RemoveNodePin(Node, Added); }, [Node, Before]() { return Node->Pins.Num() != Before; } };
			});
			Add(UNDO_TOOL(RetargetNodeClass), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("cast Actor"), FIntPoint::ZeroValue);
				return FUndoScenario{ [Node]() { UBlueprintToolset::RetargetNodeClass(Node, AActor::StaticClass(), APawn::StaticClass()); },
					[this, Node]() { return NodeInfo(Node).Reference == TEXT("cast Pawn"); } };
			});
			Add(UNDO_TOOL(SetNodePosition), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
				return FUndoScenario{ [Node]() { UBlueprintToolset::SetNodePosition(Node, FIntPoint(777, 0)); }, [Node]() { return Node->NodePosX == 777; } };
			});
			const auto ArrangeScenario = [this](TFunction<void(UEdGraph*, const TArray<UEdGraphNode*>&)> Act)
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				TArray<UEdGraphNode*> Nodes;
				for (int32 Index = 0; Index < 3; ++Index)
				{
					Nodes.Add(UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(5000, 5000)));
				}
				return FUndoScenario{ [Graph, Nodes, Act]() { Act(Graph, Nodes); },
					[Nodes]() { return Nodes.ContainsByPredicate([](const UEdGraphNode* Node) { return Node->NodePosX != 5000 || Node->NodePosY != 5000; }); } };
			};
			Add(UNDO_TOOL(ArrangeGraphLayered), [ArrangeScenario]()
			{
				return ArrangeScenario([](UEdGraph* Graph, const TArray<UEdGraphNode*>&) { UBlueprintToolset::ArrangeGraphLayered(Graph, {}, nullptr); });
			});
			Add(UNDO_TOOL(ArrangeNodes), [ArrangeScenario]()
			{
				return ArrangeScenario([](UEdGraph* Graph, const TArray<UEdGraphNode*>& Nodes) { UBlueprintToolset::ArrangeNodes(Graph, Nodes); });
			});
			Add(UNDO_TOOL(AddCommentBox), [this]()
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				return NodeCountScenario(Graph, [Graph]() { UBlueprintToolset::AddCommentBox(Graph, TEXT("Box"), {}, FBox2D(FVector2D(0, 0), FVector2D(200, 200)), 50); });
			});
			Add(UNDO_TOOL(RemoveCommentBox), [this]()
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				UEdGraphNode_Comment* Box = UBlueprintToolset::AddCommentBox(Graph, TEXT("Box"), {}, FBox2D(FVector2D(0, 0), FVector2D(200, 200)), 50);
				return NodeCountScenario(Graph, [Box]() { UBlueprintToolset::RemoveCommentBox(Box); });
			});
			Add(UNDO_TOOL(SetCommentBoxText), [this]()
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				UEdGraphNode_Comment* Box = UBlueprintToolset::AddCommentBox(Graph, TEXT("Box"), {}, FBox2D(FVector2D(0, 0), FVector2D(200, 200)), 50);
				return FUndoScenario{ [Box]() { UBlueprintToolset::SetCommentBoxText(Box, TEXT("Changed")); },
					[Box]() { return UBlueprintToolset::GetCommentBoxText(Box) == TEXT("Changed"); } };
			});
			Add(UNDO_TOOL(SetNodeNote), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
				return FUndoScenario{ [Node]() { UBlueprintToolset::SetNodeNote(Node, TEXT("Note")); },
					[Node]() { return UBlueprintToolset::GetNodeNote(Node) == TEXT("Note"); } };
			});
			Add(UNDO_TOOL(SetNodeNotePinned), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
				UBlueprintToolset::SetNodeNote(Node, TEXT("Note"));
				return FUndoScenario{ [Node]() { UBlueprintToolset::SetNodeNotePinned(Node, true); }, [Node]() { return UBlueprintToolset::IsNodeNotePinned(Node); } };
			});
			const auto WireScenario = [this](bool bConnectFirst, TFunction<void(const FBlueprintPinID&, const FBlueprintPinID&)> Act, bool bExpectLinked)
			{
				UEdGraph* Graph = EventGraph(CreateActorBlueprint());
				UEdGraphNode* Print = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint(200, 200));
				UEdGraphNode* ToLower = UBlueprintToolset::CreateNode(Graph, TEXT("KismetStringLibrary.ToLower"), FIntPoint(100, 200));
				const FBlueprintPinID Input = NodeInfo(Print).InputPins[1].PinId;
				const FBlueprintPinID Output = NodeInfo(ToLower).OutputPins[0].PinId;
				if (bConnectFirst)
				{
					UBlueprintToolset::ConnectPins(Output, Input);
				}
				return FUndoScenario{ [Output, Input, Act]() { Act(Output, Input); },
					[ToLower, bExpectLinked]() { return (ToLower->Pins.ContainsByPredicate([](const UEdGraphPin* Pin) { return Pin->LinkedTo.Num() > 0; })) == bExpectLinked; } };
			};
			Add(UNDO_TOOL(ConnectPins), [WireScenario]()
			{
				return WireScenario(false, [](const FBlueprintPinID& Output, const FBlueprintPinID& Input) { UBlueprintToolset::ConnectPins(Output, Input); }, true);
			});
			Add(UNDO_TOOL(DisconnectPins), [WireScenario]()
			{
				return WireScenario(true, [](const FBlueprintPinID& Output, const FBlueprintPinID& Input) { UBlueprintToolset::DisconnectPins(Output, Input); }, false);
			});
			Add(UNDO_TOOL(SetPinValue), [this]()
			{
				UEdGraphNode* Node = UBlueprintToolset::CreateNode(EventGraph(CreateActorBlueprint()), TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
				const FBlueprintPinID Pin = FindPin(NodeInfo(Node), TEXT("InString"), true).PinId;
				return FUndoScenario{ [Pin]() { UBlueprintToolset::SetPinValue(Pin, TEXT("Changed")); },
					[this, Node]() { return FindPin(NodeInfo(Node), TEXT("InString"), true).Value == TEXT("Changed"); } };
			});
			Add(UNDO_TOOL(SetParent), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::SetParent(Blueprint, APawn::StaticClass()); },
					[Blueprint]() { return Blueprint->ParentClass == APawn::StaticClass(); } };
			});
			Add(UNDO_TOOL(AddInterface), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UClass* Interface = CreateInterfaceBlueprint(TEXT("UndoAdd"))->GeneratedClass;
				return FUndoScenario{ [Blueprint, Interface]() { UBlueprintToolset::AddInterface(Blueprint, Interface); },
					[Blueprint, Interface]() { return UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(Interface); } };
			});
			Add(UNDO_TOOL(RemoveInterface), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UClass* Interface = CreateInterfaceBlueprint(TEXT("UndoRemove"))->GeneratedClass;
				UBlueprintToolset::AddInterface(Blueprint, Interface);
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Blueprint, Interface]() { UBlueprintToolset::RemoveInterface(Blueprint, Interface, false); },
					[Blueprint, Interface]() { return !UBlueprintToolset::ListInterfaces(Blueprint, false).Contains(Interface); } };
			});
			const auto AddVariableScenario = [this](TFunction<void(UBlueprint*)> Act)
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint, Act]() { Act(Blueprint); }, [this, Blueprint]() { return HasVariable(Blueprint, TEXT("Added")); } };
			};
			Add(UNDO_TOOL(AddVariable), [AddVariableScenario]()
			{
				return AddVariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::AddVariable(Blueprint, TEXT("Added"), TEXT("int"), {}); });
			});
			Add(UNDO_TOOL(AddStructVariable), [AddVariableScenario]()
			{
				return AddVariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::AddStructVariable(Blueprint, TEXT("Added"), TBaseStructure<FVector>::Get(), {}); });
			});
			Add(UNDO_TOOL(AddObjectVariable), [AddVariableScenario]()
			{
				return AddVariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::AddObjectVariable(Blueprint, TEXT("Added"), AActor::StaticClass(), {}); });
			});
			const auto VariableScenario = [this](TFunction<void(UBlueprint*)> Act, TFunction<bool(UBlueprint*)> HasChange)
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Existing"), TEXT("int"), {});
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Blueprint, Act]() { Act(Blueprint); }, [Blueprint, HasChange]() { return HasChange(Blueprint); } };
			};
			Add(UNDO_TOOL(SetVariableInstanceEditable), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::SetVariableInstanceEditable(Blueprint, TEXT("Existing"), true); },
					[](UBlueprint* Blueprint) { return !(Blueprint->NewVariables[0].PropertyFlags & CPF_DisableEditOnInstance); });
			});
			Add(UNDO_TOOL(SetVariableReadOnly), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::SetVariableReadOnly(Blueprint, TEXT("Existing"), true); },
					[](UBlueprint* Blueprint) { return UBlueprintToolset::GetVariableReadOnly(Blueprint, TEXT("Existing")); });
			});
			Add(UNDO_TOOL(SetVariableReplication), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("Existing"), EBlueprintVariableReplication::Replicated); },
					[](UBlueprint* Blueprint) { return UBlueprintToolset::GetVariableReplication(Blueprint, TEXT("Existing")) == EBlueprintVariableReplication::Replicated; });
			});
			Add(UNDO_TOOL(SetVariableFlags), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { FBlueprintVariableFlags Flags; Flags.bTransient = true; Flags.Units = FString(TEXT("cm")); UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Existing"), Flags); },
					[](UBlueprint* Blueprint) { return UBlueprintToolset::GetVariableFlags(Blueprint, TEXT("Existing")).bTransient.Get(false); });
			});
			Add(UNDO_TOOL(SetVariableCategory), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::SetVariableCategory(Blueprint, TEXT("Existing"), TEXT("Changed")); },
					[](UBlueprint* Blueprint) { return UBlueprintToolset::GetVariableCategory(Blueprint, TEXT("Existing")) == TEXT("Changed"); });
			});
			Add(UNDO_TOOL(SetVariableTooltip), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::SetVariableTooltip(Blueprint, TEXT("Existing"), TEXT("Changed")); },
					[](UBlueprint* Blueprint) { return UBlueprintToolset::GetVariableTooltip(Blueprint, TEXT("Existing")) == TEXT("Changed"); });
			});
			Add(UNDO_TOOL(RemoveVariable), [this, VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::RemoveVariable(Blueprint, TEXT("Existing")); },
					[this](UBlueprint* Blueprint) { return !HasVariable(Blueprint, TEXT("Existing")); });
			});
			Add(UNDO_TOOL(RenameVariable), [this, VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::RenameVariable(Blueprint, TEXT("Existing"), TEXT("Renamed")); },
					[this](UBlueprint* Blueprint) { return HasVariable(Blueprint, TEXT("Renamed")); });
			});
			Add(UNDO_TOOL(ChangeVariableType), [VariableScenario]()
			{
				return VariableScenario([](UBlueprint* Blueprint) { UBlueprintToolset::ChangeVariableType(Blueprint, TEXT("Existing"), TEXT("Float")); },
					[](UBlueprint* Blueprint) { return Blueprint->NewVariables[0].VarType.PinCategory == UEdGraphSchema_K2::PC_Real; });
			});
			Add(UNDO_TOOL(RenameGraph), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UEdGraph* Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Function"), {});
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Graph]() { UBlueprintToolset::RenameGraph(Graph, TEXT("Renamed")); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("Renamed")); } };
			});
			Add(UNDO_TOOL(RenameDispatcher), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnDied"));
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::RenameDispatcher(Blueprint, TEXT("OnDied"), TEXT("OnDefeated")); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("OnDefeated")); } };
			});
			Add(UNDO_TOOL(SetClassSettings), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint]() { FBlueprintClassSettings Settings; Settings.DisplayName = FString(TEXT("Undone")); UBlueprintToolset::SetClassSettings(Blueprint, Settings); },
					[Blueprint]() { return Blueprint->BlueprintDisplayName == TEXT("Undone"); } };
			});
			Add(UNDO_TOOL(AddEventGraph), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::AddEventGraph(Blueprint, TEXT("Undone")); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("Undone")); } };
			});
			Add(UNDO_TOOL(MoveVariable), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UBlueprintToolset::AddVariable(Blueprint, TEXT("First"), TEXT("int"), {});
				UBlueprintToolset::AddVariable(Blueprint, TEXT("Second"), TEXT("int"), {});
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::MoveVariable(Blueprint, TEXT("Second"), 0); },
					[Blueprint]() { return Blueprint->NewVariables[0].VarName == FName(TEXT("Second")); } };
			});
			Add(UNDO_TOOL(MoveVariableToParent), [this]()
			{
				UBlueprint* Parent = CreateActorBlueprint(TEXT("Parent"));
				UBlueprintToolset::CompileBlueprint(Parent, false);
				UBlueprint* Child = CreateTestBlueprint(TEXT("Child"), Parent->GeneratedClass);
				UBlueprintToolset::AddVariable(Child, TEXT("Moved"), TEXT("int"), {});
				UBlueprintToolset::CompileBlueprint(Child, false);
				return FUndoScenario{ [Child]() { UBlueprintToolset::MoveVariableToParent(Child, TEXT("Moved")); },
					[Child]() { return FBlueprintEditorUtils::FindNewVariableIndex(Child, TEXT("Moved")) == INDEX_NONE; } };
			});
			Add(UNDO_TOOL(MoveGraph), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UEdGraph* First = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("First"), {});
				UEdGraph* Second = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Second"), {});
				return FUndoScenario{ [First, Second]() { UBlueprintToolset::MoveGraph(Second, First); },
					[Blueprint, First, Second]() { return Blueprint->FunctionGraphs.IndexOfByKey(Second) < Blueprint->FunctionGraphs.IndexOfByKey(First); } };
			});
			Add(UNDO_TOOL(MoveCategory), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				for (const TCHAR* Category : { TEXT("Alpha"), TEXT("Beta") })
				{
					FBlueprintAddVariableOptions Options;
					Options.Category = Category;
					UBlueprintToolset::AddVariable(Blueprint, Category, TEXT("int"), Options);
				}
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::MoveCategory(Blueprint, TEXT("Beta"), TEXT("Alpha")); },
					[Blueprint]()
					{
						const int32 Beta = Blueprint->CategorySorting.IndexOfByKey(FName(TEXT("Beta")));
						return Beta != INDEX_NONE && Beta < Blueprint->CategorySorting.IndexOfByKey(FName(TEXT("Alpha")));
					} };
			});
			Add(UNDO_TOOL(SetDispatcherSignature), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("Report"), {});
				UBlueprintToolset::AddFunctionParam(Function, TEXT("Amount"), TEXT("int"), true, {});
				UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnReport"));
				UBlueprintToolset::CompileBlueprint(Blueprint, false);
				return FUndoScenario{ [Dispatcher]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, TEXT("Report")); },
					[Dispatcher]() { return UBlueprintToolset::ParamNameExists(Dispatcher, TEXT("Amount"), true); } };
			});
			Add(UNDO_TOOL(AddEventDispatcher), [this]()
			{
				UBlueprint* Blueprint = CreateActorBlueprint();
				return FUndoScenario{ [Blueprint]() { UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnUndone")); },
					[this, Blueprint]() { return HasGraph(Blueprint, TEXT("OnUndone")); } };
			});
#undef UNDO_TOOL

			int32 Matched = 0;
			for (TFieldIterator<UFunction> It(UBlueprintToolset::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
			{
				const FName Tool = It->GetFName();
				const bool bMutating = It->GetMetaData(TEXT("AIAccessMode")) == TEXT("Write");
				if (!bMutating || NotUndoable.Contains(Tool))
				{
					continue;
				}
				const TFunction<FUndoScenario()>* Make = Scenarios.Find(Tool);
				if (!TestNotNull(FString::Printf(TEXT("%s has an undo scenario"), *Tool.ToString()), Make))
				{
					continue;
				}
				++Matched;
				const FUndoScenario Scenario = (*Make)();
				GEditor->ResetTransaction(FText::FromString(TEXT("BlueprintToolsetUndoTest")));
				const FString Error = CaptureError(Scenario.Act);
				TestEqual(FString::Printf(TEXT("%s raises nothing"), *Tool.ToString()), Error, FString());
				TestTrue(FString::Printf(TEXT("%s changes the Blueprint"), *Tool.ToString()), Scenario.HasChange());
				if (!TestEqual(FString::Printf(TEXT("%s records one undo transaction"), *Tool.ToString()), GEditor->Trans->GetQueueLength(), 1))
				{
					continue;
				}
				GEditor->UndoTransaction();
				TestFalse(FString::Printf(TEXT("%s is undone"), *Tool.ToString()), Scenario.HasChange());
			}
			GEditor->ResetTransaction(FText::FromString(TEXT("BlueprintToolsetUndoTest")));
			TestEqual(TEXT("Every scenario names a mutating tool"), Scenarios.Num(), Matched);
		});
	});

	// -------------------------------------------------------------------------
	// Names too long for an FName: building one is a fatal error, so each tool refuses or misses instead.
	// -------------------------------------------------------------------------

	Describe(TEXT("Names too long for an FName"), [this]()
	{
		const FString TooLong = FString::ChrN(1100, TEXT('L'));
		const TCHAR* const NameLimit = TEXT("a name can hold at most 1023");

		It(TEXT("AddEventGraph refuses a graph name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::AddEventGraph(Blueprint, TooLong); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("AddFunctionParam refuses a dispatcher param name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnLong"));
			const FString Error = CaptureError([Dispatcher, TooLong]() { UBlueprintToolset::AddFunctionParam(Dispatcher, TooLong, TEXT("int"), true, {}); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("AddFunctionParam refuses a function input or output name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("WithLongParam"), {});
			for (const bool bInput : { true, false })
			{
				const FString Error = CaptureError([Function, TooLong, bInput]() { UBlueprintToolset::AddFunctionParam(Function, TooLong, TEXT("int"), bInput, {}); });
				TestTrue(FString::Printf(TEXT("input %d names the limit (got: %s)"), bInput ? 1 : 0, *Error.Left(300)), Error.Contains(NameLimit));
			}
		});

		It(TEXT("SetCreateEventFunction refuses a function name too long for a name as incompatible"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(EventGraph(Blueprint), TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			const FString Error = CaptureError([CreateEventNode, TooLong]() { UBlueprintToolset::SetCreateEventFunction(CreateEventNode, TooLong); });
			TestTrue(FString::Printf(TEXT("says it is not compatible (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("is not a compatible function")));
		});

		It(TEXT("AddMatchingDelegateFunction and AddMatchingDelegateEvent refuse a name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			UK2Node_CreateDelegate* CreateEventNode = CreateEventBoundToCall(EventGraph(Blueprint), TEXT("SwapAudioOutputDevice"), TEXT("OnCompletedDeviceSwap"));
			FString Error = CaptureError([CreateEventNode, TooLong]() { UBlueprintToolset::AddMatchingDelegateFunction(CreateEventNode, TooLong); });
			TestTrue(FString::Printf(TEXT("the function names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
			Error = CaptureError([CreateEventNode, TooLong]() { UBlueprintToolset::AddMatchingDelegateEvent(CreateEventNode, TooLong); });
			TestTrue(FString::Printf(TEXT("the event names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("AddComponentBoundEvent misses an event name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			USphereComponent* Sphere = AddSphereComponent(Blueprint);
			UEdGraph* Graph = EventGraph(Blueprint);
			const FString Error = CaptureError([Sphere, Graph, TooLong]() { UBlueprintToolset::AddComponentBoundEvent(Sphere, TooLong, Graph); });
			TestTrue(FString::Printf(TEXT("says it failed (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("Failed to create bound event")));
		});

		It(TEXT("AddVariable refuses a member or local name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::AddVariable(Blueprint, TooLong, TEXT("int"), {}); });
			TestTrue(FString::Printf(TEXT("the member names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
			FBlueprintAddVariableOptions Local;
			Local.Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("WithLongLocal"), {});
			Error = CaptureError([Blueprint, TooLong, Local]() { UBlueprintToolset::AddVariable(Blueprint, TooLong, TEXT("int"), Local); });
			TestTrue(FString::Printf(TEXT("the local names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("MoveVariableToParent misses a variable name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Parent = CreateActorBlueprint(TEXT("LongMoveParent"));
			UBlueprintToolset::CompileBlueprint(Parent, false);
			UBlueprint* Child = CreateTestBlueprint(TEXT("LongMoveChild"), Parent->GeneratedClass);
			UBlueprintToolset::AddVariable(Child, TEXT("Health"), TEXT("int"), {});
			const FString Error = CaptureError([Child, TooLong]() { UBlueprintToolset::MoveVariableToParent(Child, TooLong); });
			TestTrue(FString::Printf(TEXT("says it is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
			TestEqual(TEXT("The child keeps its variable"), Child->NewVariables.Num(), 1);
			TestEqual(TEXT("The parent gains nothing"), Parent->NewVariables.Num(), 0);
		});

		// A category is free text, so one can be longer than a name; sorting it would build that name.
		const auto CategoryTooLong = [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FBlueprintAddVariableOptions Alpha;
			Alpha.Category = TEXT("Alpha");
			UBlueprintToolset::AddVariable(Blueprint, TEXT("First"), TEXT("int"), Alpha);
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Second"), TEXT("int"), {});
			Blueprint->NewVariables[1].Category = FText::FromString(TooLong);
			return Blueprint;
		};

		It(TEXT("MoveCategory refuses a Category too long for a name"), [this, TooLong, NameLimit, CategoryTooLong]()
		{
			UBlueprint* Blueprint = CategoryTooLong();
			const TArray<FName> Before = Blueprint->CategorySorting;
			FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::MoveCategory(Blueprint, TooLong, TEXT("Alpha")); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit) && Error.Contains(TEXT("Category")));
			TestTrue(TEXT("The sorting is unchanged"), Blueprint->CategorySorting == Before);
			Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::MoveCategory(Blueprint, TooLong + TEXT("X"), TEXT("Alpha")); });
			TestTrue(FString::Printf(TEXT("a long text that is no category is not one (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("is not a category")));
		});

		It(TEXT("MoveCategory refuses a BeforeCategory too long for a name"), [this, TooLong, NameLimit, CategoryTooLong]()
		{
			UBlueprint* Blueprint = CategoryTooLong();
			const TArray<FName> Before = Blueprint->CategorySorting;
			FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::MoveCategory(Blueprint, TEXT("Alpha"), TooLong); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit) && Error.Contains(TEXT("BeforeCategory")));
			TestTrue(TEXT("The sorting is unchanged"), Blueprint->CategorySorting == Before);
			Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::MoveCategory(Blueprint, TEXT("Alpha"), TooLong + TEXT("X")); });
			TestTrue(FString::Printf(TEXT("a long text that is no category is not one (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("is not a category")));
		});

		It(TEXT("SetVariableFlags misses a GetOptions or RepNotifyFunction name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Label"), TEXT("string"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("Health"), EBlueprintVariableReplication::Replicated);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintVariableFlags Options;
			Options.GetOptions = TooLong;
			FString Error = CaptureError([Blueprint, Options]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Label"), Options); });
			TestTrue(FString::Printf(TEXT("GetOptions is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
			FBlueprintVariableFlags Notify;
			Notify.RepNotifyFunction = TooLong;
			Error = CaptureError([Blueprint, Notify]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), Notify); });
			TestTrue(FString::Printf(TEXT("RepNotifyFunction is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
		});

		It(TEXT("RemoveVariable misses a member or local name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::RemoveVariable(Blueprint, TooLong); });
			TestTrue(FString::Printf(TEXT("the member is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("WithoutLongLocal"), {});
			Error = CaptureError([Blueprint, TooLong, Function]() { UBlueprintToolset::RemoveVariable(Blueprint, TooLong, Function); });
			TestTrue(FString::Printf(TEXT("the local is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
		});

		It(TEXT("RenameVariable refuses a new name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Count"), TEXT("int"), {});
			const FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::RenameVariable(Blueprint, TEXT("Count"), TooLong); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("AddEventDispatcher refuses a name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::AddEventDispatcher(Blueprint, TooLong); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("RenameDispatcher misses a dispatcher name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			const FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::RenameDispatcher(Blueprint, TooLong, TEXT("OnRenamed")); });
			TestTrue(FString::Printf(TEXT("is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
		});

		It(TEXT("SetDispatcherSignature misses a function name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnSigned"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			const FString Error = CaptureError([Dispatcher, TooLong]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, TooLong); });
			TestTrue(FString::Printf(TEXT("is not found (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")));
		});
	});

	// -------------------------------------------------------------------------
	// A numbered name whose base no FName holds, such as Missing_7, must not find an item named None_7.
	// -------------------------------------------------------------------------

	Describe(TEXT("Numbered names whose base is not a name"), [this]()
	{
		// A fresh base per run, so no earlier test or run can have made it a name.
		auto MissingNumbered = []()
		{
			return FString::Printf(TEXT("Missing%s_7"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		};

		It(TEXT("RemoveVariable refuses a missing member and keeps the member named None_7"), [this, MissingNumbered]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("None_7"), TEXT("int"), {});
			if (!TestTrue(TEXT("the None_7 member exists"), HasVariable(Blueprint, TEXT("None_7"))))
			{
				return;
			}
			const FString Missing = MissingNumbered();
			const FString Error = CaptureError([Blueprint, &Missing]() { UBlueprintToolset::RemoveVariable(Blueprint, Missing); });
			TestTrue(FString::Printf(TEXT("refuses, naming the missing member (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")) && Error.Contains(Missing));
			TestTrue(TEXT("the None_7 member is still there"), HasVariable(Blueprint, TEXT("None_7")));
		});

		It(TEXT("RemoveVariable refuses a missing local and keeps the local named None_7"), [this, MissingNumbered]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Function = UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("WithNumberedLocal"), {});
			FBlueprintAddVariableOptions Local;
			Local.Graph = Function;
			UBlueprintToolset::AddVariable(Blueprint, TEXT("None_7"), TEXT("int"), Local);
			if (!TestNotNull(TEXT("the None_7 local exists"), FBlueprintEditorUtils::FindLocalVariable(Blueprint, Function, FName(TEXT("None_7")))))
			{
				return;
			}
			const FString Missing = MissingNumbered();
			const FString Error = CaptureError([Blueprint, &Missing, Function]() { UBlueprintToolset::RemoveVariable(Blueprint, Missing, Function); });
			TestTrue(FString::Printf(TEXT("refuses, naming the missing local (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")) && Error.Contains(Missing));
			TestNotNull(TEXT("the None_7 local is still there"), FBlueprintEditorUtils::FindLocalVariable(Blueprint, Function, FName(TEXT("None_7"))));
		});

		It(TEXT("RenameDispatcher refuses a missing dispatcher and keeps the dispatcher named None_7"), [this, MissingNumbered]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("None_7"));
			auto HasDispatcher = [Blueprint](const TCHAR* Name)
			{
				return UBlueprintToolset::ListEventDispatchers(Blueprint).ContainsByPredicate([Name](const UEdGraph* Graph) { return Graph->GetName() == Name; });
			};
			if (!TestTrue(TEXT("the None_7 dispatcher exists"), HasDispatcher(TEXT("None_7"))))
			{
				return;
			}
			const FString Missing = MissingNumbered();
			const FString Error = CaptureError([Blueprint, &Missing]() { UBlueprintToolset::RenameDispatcher(Blueprint, Missing, TEXT("OnRenamed")); });
			TestTrue(FString::Printf(TEXT("refuses, naming the missing dispatcher (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")) && Error.Contains(Missing));
			TestTrue(TEXT("the None_7 dispatcher keeps its name"), HasDispatcher(TEXT("None_7")) && !HasDispatcher(TEXT("OnRenamed")));
		});

		It(TEXT("SetDispatcherSignature refuses a missing function instead of using the function named None_7"), [this, MissingNumbered]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("None_7"), {});
			UEdGraph* Dispatcher = UBlueprintToolset::AddEventDispatcher(Blueprint, TEXT("OnSigned"));
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			if (!TestNotNull(TEXT("the None_7 function exists"), Blueprint->SkeletonGeneratedClass->FindFunctionByName(FName(TEXT("None_7")))))
			{
				return;
			}
			const FString Missing = MissingNumbered();
			const FString Error = CaptureError([Dispatcher, &Missing]() { UBlueprintToolset::SetDispatcherSignature(Dispatcher, Missing); });
			TestTrue(FString::Printf(TEXT("refuses, naming the missing function (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("not found")) && Error.Contains(Missing));
		});

		It(TEXT("SetVariableFlags refuses a missing RepNotifyFunction instead of using the function named None_7"), [this, MissingNumbered]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddFunctionGraph(Blueprint, TEXT("None_7"), {});
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Health"), TEXT("int"), {});
			UBlueprintToolset::SetVariableReplication(Blueprint, TEXT("Health"), EBlueprintVariableReplication::Replicated);
			UBlueprintToolset::CompileBlueprint(Blueprint, false);
			FBlueprintVariableFlags Notify;
			Notify.RepNotifyFunction = MissingNumbered();
			const FString Error = CaptureError([Blueprint, Notify]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Health"), Notify); });
			TestTrue(FString::Printf(TEXT("refuses, naming the missing function (got: %s)"), *Error.Left(300)),
				Error.Contains(TEXT("not found")) && Error.Contains(Notify.RepNotifyFunction.GetValue()));
		});
	});

	// -------------------------------------------------------------------------
	// Names and paths too long for an FName that tools hand to library lookups.
	// -------------------------------------------------------------------------

	Describe(TEXT("Long names reaching library lookups"), [this]()
	{
		const FString TooLong = FString::ChrN(1100, TEXT('L'));
		const TCHAR* const NameLimit = TEXT("a name can hold at most 1023");

		It(TEXT("AddFunctionGraph survives a graph name too long for a name"), [this, TooLong]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = nullptr;
			const FString Error = CaptureError([Blueprint, TooLong, &Graph]() { Graph = UBlueprintToolset::AddFunctionGraph(Blueprint, TooLong, {}); });
			AddInfo(FString::Printf(TEXT("graph %s, error: %s"), Graph ? *Graph->GetName().Left(60) : TEXT("none"), *Error.Left(300)));
			TestTrue(TEXT("any graph made has a name that fits"), !Graph || Graph->GetName().Len() < NAME_SIZE);
		});

		It(TEXT("AddEvent refuses an event name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			FString Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::AddEvent(Blueprint, TooLong, {}); });
			TestFalse(FString::Printf(TEXT("a bare name is refused (got: %s)"), *Error.Left(300)), Error.IsEmpty());
			Error = CaptureError([Blueprint, TooLong]() { UBlueprintToolset::AddEvent(Blueprint, TEXT("Custom|") + TooLong, {}); });
			TestTrue(FString::Printf(TEXT("a custom event names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("AddTimeline refuses a timeline name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UEdGraph* Graph = EventGraph(Blueprint);
			const FString Error = CaptureError([Blueprint, Graph, TooLong]() { UBlueprintToolset::AddTimeline(Blueprint, Graph, TooLong); });
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("CreateReferencedNode refuses a reference too long for a name"), [this, TooLong]()
		{
			UEdGraph* Graph = EventGraph(CreateActorBlueprint());
			for (const FString& Reference : { TooLong, TEXT("KismetSystemLibrary.") + TooLong, TEXT("/Game/") + TooLong + TEXT(".") + TooLong,
				TEXT("/Script/Engine.") + TooLong + TEXT(".PrintString") })
			{
				const FString Error = CaptureError([Graph, &Reference]() { UBlueprintToolset::CreateReferencedNode(Graph, Reference, FIntPoint::ZeroValue); });
				TestFalse(FString::Printf(TEXT("%s... is refused (got: %s)"), *Reference.Left(30), *Error.Left(300)), Error.IsEmpty());
			}
		});

		It(TEXT("AddVariable refuses an enum or struct type name too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			for (const FString& TypeName : { TooLong, TEXT("/Game/") + TooLong, TEXT("/Script/Engine.") + TooLong })
			{
				const FString Error = CaptureError([Blueprint, &TypeName]() { UBlueprintToolset::AddVariable(Blueprint, TEXT("Typed"), TypeName, {}); });
				TestTrue(FString::Printf(TEXT("%s... names the limit (got: %s)"), *TypeName.Left(30), *Error.Left(300)), Error.Contains(NameLimit));
			}
		});

		It(TEXT("SetVariableFlags refuses a BitmaskEnum too long for a name"), [this, TooLong, NameLimit]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint();
			UBlueprintToolset::AddVariable(Blueprint, TEXT("Mask"), TEXT("int"), {});
			for (const FString& EnumName : { TooLong, TEXT("/Script/Engine.") + TooLong })
			{
				FBlueprintVariableFlags Flags;
				Flags.bBitmask = true;
				Flags.BitmaskEnum = EnumName;
				const FString Error = CaptureError([Blueprint, Flags]() { UBlueprintToolset::SetVariableFlags(Blueprint, TEXT("Mask"), Flags); });
				TestTrue(FString::Printf(TEXT("%s... names the limit (got: %s)"), *EnumName.Left(30), *Error.Left(300)), Error.Contains(NameLimit));
			}
		});
	});

	// -------------------------------------------------------------------------
	// Type ids in a localized editor
	// -------------------------------------------------------------------------

	// Pin type ids are built from source text, so they are the same in every editor language.
	// The case injects a translation and restores the current language's text after.
	Describe(TEXT("Locale"), [this]()
	{
		const auto SetTranslation = [](const TCHAR* Namespace, const TCHAR* Key, const FString& Source, const FString& Translation)
		{
			FTextLocalizationResource Resource;
			Resource.AddEntry(Namespace, Key, Source, Translation, /*InPriority=*/0);
			FTextLocalizationManager::Get().UpdateFromLocalizationResource(Resource);
		};

		It(TEXT("keeps pin type ids English while the exec category is localized"), [this, SetTranslation]()
		{
			UBlueprint* Blueprint = CreateActorBlueprint(TEXT("LocaleExec"));
			UEdGraph* Graph = EventGraph(Blueprint);
			UEdGraphNode* Print = UBlueprintToolset::CreateNode(Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			if (!TestNotNull(TEXT("PrintString created"), Print))
			{
				return;
			}
			const FString Source = TEXT("Exec");
			const FText Exec = FText::AsLocalizable_Advanced(TEXT("KismetSchema"), TEXT("Exec"), *Source);
			const FString Previous = Exec.ToString();
			SetTranslation(TEXT("KismetSchema"), TEXT("Exec"), Source, TEXT("LOCTEST Exec"));
			ON_SCOPE_EXIT { SetTranslation(TEXT("KismetSchema"), TEXT("Exec"), Source, Previous); };
			TestTrue(TEXT("the injected translation resolves"),
				Exec.ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
			bool bHasExec = false;
			for (const FBlueprintPinInfo& Pin : NodeInfo(Print).InputPins)
			{
				bHasExec |= Pin.TypeId.Equals(TEXT("Exec"), ESearchCase::CaseSensitive);
			}
			TestTrue(TEXT("the exec pin type id stays English"), bHasExec);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
