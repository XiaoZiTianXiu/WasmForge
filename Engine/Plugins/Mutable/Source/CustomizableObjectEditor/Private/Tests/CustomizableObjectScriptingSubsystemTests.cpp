// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectScriptingSubsystem.h"

#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCO/CustomizableObjectSystem.h"
#include "MuR/Model.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCOE/CompilationOptions.h"
#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CustomizableObjectNodeObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"

#include "Algo/AllOf.h"
#include "Algo/Transform.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/ArrayView.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Editor/AssetReferenceFilter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshLODSettings.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::CustomizableObjectScripting::Tests
{
	/** A project asset reference policy for tests: refuses the assets whose path contains Marker. */
	class FRefusingAssetReferenceFilter : public IAssetReferenceFilter
	{
	public:
		explicit FRefusingAssetReferenceFilter(const FString& InMarker)
			: Marker(InMarker)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			const bool bPasses = !AssetData.GetObjectPathString().Contains(Marker);
			if (!bPasses && OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("test policy"));
			}

			return bPasses;
		}

	private:
		FString Marker;
	};


	/** Installs FRefusingAssetReferenceFilter as the editor's asset reference policy while in scope, then restores the previous one. */
	struct FScopedRefusingReferencePolicy
	{
		explicit FScopedRefusingReferencePolicy(const FString& Marker)
			: Original(GEditor->OnMakeAssetReferenceFilter())
		{
			GEditor->OnMakeAssetReferenceFilter().BindLambda([Marker](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
			{
				return MakeShared<FRefusingAssetReferenceFilter>(Marker);
			});
		}

		~FScopedRefusingReferencePolicy()
		{
			GEditor->OnMakeAssetReferenceFilter() = Original;
		}

		UEditorEngine::FOnMakeAssetReferenceFilter Original;
	};


	/** Hides a folder from the user, as a UEFN folder permission list does, while in scope. */
	struct FScopedHiddenFolder
	{
		explicit FScopedHiddenFolder(const FString& Folder)
		{
			IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(OwnerName, FStringView(Folder));
		}

		~FScopedHiddenFolder()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(OwnerName);
		}

		const FName OwnerName = TEXT("MutableScriptingTests");
	};


	/** Makes a folder read-only, as a project's writable folder permission list does (e.g. UEFN's engine and plugin content). */
	struct FScopedReadOnlyFolder
	{
		explicit FScopedReadOnlyFolder(const FString& Folder)
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(OwnerName, FStringView(Folder));
		}

		~FScopedReadOnlyFolder()
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(OwnerName);
		}

		const FName OwnerName = TEXT("MutableScriptingTests");
	};
}

// Tests UCustomizableObjectScriptingSubsystem, the Customizable Object Python API and AI agent toolset: the success path
// of every function, every error it raises (each one logs an error, with its "[Code:Argument]" tag, when called from C++),
// and the regressions found while writing it. Objects are created under /Game/MutableScriptingTests, never saved, and deleted
// after each test.
BEGIN_DEFINE_SPEC(FCustomizableObjectScriptingSubsystemSpec, "System.Plugins.Mutable.Scripting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UCustomizableObjectScriptingSubsystem* Scripting = nullptr;
	FString Folder;
	TArray<TWeakObjectPtr<UObject>> ObjectsToDelete;

	/** Tickers of latent tests, removed after each test, also when it times out. */
	TArray<FTSTicker::FDelegateHandle> Tickers;

	/** Creates a root Customizable Object in the test folder. */
	UCustomizableObject* CreateObject(const FString& Name, bool bMakeUniqueName = false)
	{
		UCustomizableObject* Object = Scripting->CreateCustomizableObject(Folder / Name, nullptr, FString(), bMakeUniqueName);
		ObjectsToDelete.Add(Object);
		return Object;
	}


	FString GetPackageName(const UObject* Object) const
	{
		return Object ? Object->GetPackage()->GetName() : FString();
	}


	/** Creates a Macro Library in the test folder, holding one macro. */
	UCustomizableObjectMacroLibrary* CreateLibrary(const FString& Name, const FString& MacroName)
	{
		UCustomizableObjectMacroLibrary* Library = Scripting->CreateMacroLibrary(Folder / Name, MacroName);
		ObjectsToDelete.Add(Library);
		return Library;
	}


	/** The names of the pins of a macro graph's Inputs or Outputs node, in order. */
	TArray<FString> GetIONodePinNames(const UCustomizableObjectMacroLibrary* Library, const FString& MacroName, ECOMacroIOType Type) const
	{
		TArray<FString> Names;
		if (!Library)
		{
			return Names;
		}

		const UCustomizableObjectMacro* Macro = Library->FindMacro(FName(MacroName));
		if (!Macro)
		{
			return Names;
		}

		const UCustomizableObjectNodeTunnel* IONode = Macro->GetIONode(Type);
		if (!IONode)
		{
			return Names;
		}

		for (const UEdGraphPin* Pin : IONode->Pins)
		{
			FString PinName = Pin->PinName.ToString();
			Names.Add(MoveTemp(PinName));
		}

		return Names;
	}


	const FCustomizableObjectScriptingPinInfo* FindPin(const FCustomizableObjectScriptingNodeInfo& Node, const FString& Name, const FString& Direction) const
	{
		return Node.Pins.FindByPredicate([&](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Name == Name && Pin.Direction == Direction; });
	}


	/** The details of Pin in Node, or nullptr if Pin is null or Node has none for it. Node must come from a function returning a single node. */
	const FCustomizableObjectScriptingPinDetails* FindPinDetails(const FCustomizableObjectScriptingNodeInfo& Node, const FCustomizableObjectScriptingPinInfo* Pin) const
	{
		if (!Pin)
		{
			return nullptr;
		}

		return Node.PinDetails.FindByPredicate([Pin](const FCustomizableObjectScriptingPinDetails& Details) { return Details.Path == Pin->Path; });
	}


	/** The first pin of Node whose details pass Predicate, from a node returned by a function returning a single node; nullptr if none passes. */
	template<typename PredicateType>
	const FCustomizableObjectScriptingPinInfo* FindPinByDetails(const FCustomizableObjectScriptingNodeInfo& Node, PredicateType Predicate) const
	{
		for (int32 Index = 0; Index < Node.Pins.Num() && Index < Node.PinDetails.Num(); ++Index)
		{
			if (Predicate(Node.Pins[Index], Node.PinDetails[Index]))
			{
				return &Node.Pins[Index];
			}
		}

		return nullptr;
	}


	FString GetPropertyValue(const FCustomizableObjectScriptingNodeInfo& Node, const FString& Name) const
	{
		const FCustomizableObjectScriptingPropertyInfo* Property = Node.Properties.FindByPredicate(
			[&](const FCustomizableObjectScriptingPropertyInfo& Info) { return Info.Name == Name; });
		return Property ? Property->Value : FString();
	}


	const FCustomizableObjectScriptingPropertyInfo* FindProperty(const TArray<FCustomizableObjectScriptingPropertyInfo>& Properties, const FString& Name) const
	{
		return Properties.FindByPredicate([&](const FCustomizableObjectScriptingPropertyInfo& Info) { return Info.Name == Name; });
	}


	FString GetLayoutSetting(const FCustomizableObjectScriptingLayoutInfo& Layout, const FString& Name) const
	{
		const FCustomizableObjectScriptingPropertyInfo* Setting = FindProperty(Layout.Properties, Name);
		return Setting ? Setting->Value : FString();
	}


	FString GetBlockField(const FCustomizableObjectScriptingLayoutBlockInfo& Block, const FString& Name) const
	{
		const FCustomizableObjectScriptingPropertyInfo* Field = FindProperty(Block.Properties, Name);
		return Field ? Field->Value : FString();
	}


	/** A block's Min or Max as a cell, parsed from its text value. */
	FIntPoint GetBlockCell(const FCustomizableObjectScriptingLayoutBlockInfo& Block, const FString& Name) const
	{
		int32 X = 0;
		int32 Y = 0;
		const FString Value = GetBlockField(Block, Name);
		FParse::Value(*Value, TEXT("X="), X);
		FParse::Value(*Value, TEXT("Y="), Y);
		return FIntPoint(X, Y);
	}


	FString GetObjectPropertyValue(const FCustomizableObjectScriptingObjectInfo& Info, const FString& Name) const
	{
		const FCustomizableObjectScriptingPropertyInfo* Property = Info.Properties.FindByPredicate(
			[&](const FCustomizableObjectScriptingPropertyInfo& Candidate) { return Candidate.Name == Name; });
		return Property ? Property->Value : FString();
	}


	bool HasObjectProperty(const FCustomizableObjectScriptingObjectInfo& Info, const FString& Name) const
	{
		return Info.Properties.ContainsByPredicate([&](const FCustomizableObjectScriptingPropertyInfo& Candidate) { return Candidate.Name == Name; });
	}


	/** Compiles the object asynchronously and, once the result completes, checks the editor ticked meanwhile and calls Then. */
	void CompileAsync(UCustomizableObject* Object, const FDoneDelegate& Done, TFunction<void(const UCustomizableObjectScriptingCompileAsyncResult&)> Then)
	{
		UCustomizableObjectScriptingCompileAsyncResult* AsyncResult = Scripting->CompileCustomizableObject(Object, false);
		if (!TestNotNull(TEXT("Async result"), AsyncResult))
		{
			Done.Execute();
			return;
		}

		TestFalse(TEXT("Returns before the compilation ends"), AsyncResult->bIsComplete);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[this, Done, Then = MoveTemp(Then), StrongResult = TStrongObjectPtr<UCustomizableObjectScriptingCompileAsyncResult>(AsyncResult), Ticks = 0](float) mutable
		{
			++Ticks;
			if (!StrongResult->bIsComplete)
			{
				return true;
			}

			// Ticks is kept between calls: the ticker calls the same mutable lambda every tick
			TestTrue(TEXT("The editor ticked while compiling"), Ticks > 1); //-V547
			TestTrue(TEXT("No error"), StrongResult->Error.IsEmpty());
			Then(*StrongResult);
			Done.Execute();
			return false;
		}));
	}


	/** The base Object node of a graph: the node that cannot be removed. */
	FCustomizableObjectScriptingNodeInfo GetBaseNode(UCustomizableObject* Object)
	{
		const FCustomizableObjectScriptingGraphInfo Graph = Scripting->GetGraphInfo(Object);
		const FCustomizableObjectScriptingNodeInfo* Base = Graph.Nodes.FindByPredicate(
			[](const FCustomizableObjectScriptingNodeInfo& Node) { return !Node.bCanDelete; });
		return Base ? *Base : FCustomizableObjectScriptingNodeInfo();
	}


	FCustomizableObjectScriptingNodeInfo AddFloatParameter(UCustomizableObject* Object)
	{
		return Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeFloatParameter"),
			{ { TEXT("ParameterName"), TEXT("Height") }, { TEXT("DefaultValue"), TEXT("0.25") } }, FVector2D(-400, 0));
	}

	/**
	 * Compiles an object before returning, through the runtime: the instance tests need a compiled object to start from.
	 * CompileCustomizableObject compiles in the background, and its own tests wait for it.
	 */
	bool CompileNow(UCustomizableObject* Object)
	{
		bool bErrors = true;
		FCompileParams Params;
		Params.bAsync = false;
		Params.bSkipIfNotOutOfDate = false;
		Params.CallbackNative.BindLambda([&bErrors](const FCompileCallbackParams& CallbackParams)
		{
			bErrors = CallbackParams.bRequestFailed || CallbackParams.bErrors;
		});

		Object->Compile(Params);
		return TestFalse(TEXT("Compile errors"), bErrors) && TestTrue(TEXT("Compiled"), Object->IsCompiled());
	}


	/** Waits until an async result completes, then calls Then. Fails the test if the result never completes. */
	template<typename ResultType>
	void WaitForResult(ResultType* AsyncResult, const FDoneDelegate& Done, TFunction<void(const ResultType&)> Then)
	{
		if (!TestNotNull(TEXT("Async result"), AsyncResult))
		{
			Done.Execute();
			return;
		}

		Tickers.Add(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Done, Then = MoveTemp(Then), StrongResult = TStrongObjectPtr<ResultType>(AsyncResult)](float)
		{
			if (!StrongResult->bIsComplete)
			{
				return true;
			}

			Then(*StrongResult);
			Done.Execute();
			return false;
		})));
	}


	/** Creates an instance of Object in the test folder. */
	UCustomizableObjectInstance* CreateInstance(UCustomizableObject* Object, const FString& Name)
	{
		UCustomizableObjectInstance* Instance = Scripting->CreateCustomizableObjectInstance(Folder / Name, Object);
		ObjectsToDelete.Add(Instance);
		return Instance;
	}


	/**
	 * Creates and compiles an object with a component whose mesh is a Skeletal Mesh Parameter, "Body Mesh", defaulting to
	 * SkeletalCubeMesh, and two states, "Default" and "Mesh Selection". Null if it does not compile.
	 */
	UCustomizableObject* CreateCompiledObject(const FString& Name)
	{
		UCustomizableObject* Object = CreateUncompiledObject(Name);
		return CompileNow(Object) ? Object : nullptr;
	}


	/** Creates the object CreateCompiledObject compiles, without compiling it. */
	UCustomizableObject* CreateUncompiledObject(const FString& Name)
	{
		UCustomizableObject* Object = CreateObject(Name);
		const FCustomizableObjectScriptingNodeInfo Parameter = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMeshParameter"),
			{ { TEXT("ParameterName"), TEXT("Body Mesh") }, { TEXT("DefaultValue"), SkeletalCubeMesh }, { TEXT("ReferenceValue"), SkeletalCubeMesh } }, FVector2D(-900, 0));
		const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"),
			{ { TEXT("ReferenceSkeletalMesh"), SkeletalCubeMesh } }, FVector2D(-450, 0));
		const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object);
		Scripting->AddLink(Object, Parameter.Name + TEXT(".Passthrough Skeletal Mesh"), Component.Name + TEXT(".Passthrough Skeletal Mesh"));
		Scripting->AddLink(Object, Component.Name + TEXT(".Component"), BaseNode.Name + TEXT(".Components"));
		Scripting->SetNodeProperties(Object, BaseNode.Name, { { TEXT("States"),
			TEXT("((Name=\"Default\"),(Name=\"Mesh Selection\",RuntimeParameters=(\"Body Mesh\")))") } });

		return Object;
	}


	/**
	 * Creates and compiles an object like CreateCompiledObject's, with its states, whose mesh goes through a switch driven by
	 * an enum parameter, EnumName, of values "Hat", "Cape" and "Boots". Null if it does not compile.
	 */
	UCustomizableObject* CreateCompiledObjectWithEnum(const FString& Name, const FString& EnumName = TEXT("Outfit"))
	{
		UCustomizableObject* Object = CreateObject(Name);
		const FCustomizableObjectScriptingNodeInfo Mesh = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMeshParameter"),
			{ { TEXT("ParameterName"), TEXT("Body Mesh") }, { TEXT("DefaultValue"), SkeletalCubeMesh }, { TEXT("ReferenceValue"), SkeletalCubeMesh } }, FVector2D(-1300, 0));
		const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"),
			{ { TEXT("ReferenceSkeletalMesh"), SkeletalCubeMesh } }, FVector2D(-450, 0));
		const FCustomizableObjectScriptingPinInfo* MeshInput = FindPin(Component, TEXT("Passthrough Skeletal Mesh"), TEXT("Input"));
		if (!TestNotNull(TEXT("Component mesh pin"), MeshInput))
		{
			return nullptr;
		}

		const FCustomizableObjectScriptingNodeInfo Enum = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeEnumParameter"),
			{ { TEXT("ParameterName"), EnumName }, { TEXT("Values"), TEXT("((Name=\"Hat\"),(Name=\"Cape\"),(Name=\"Boots\"))") } }, FVector2D(-1300, 300));
		const FCustomizableObjectScriptingNodeInfo Switch = Scripting->AddNode(Object, TEXT("UCONodeSwitch"), { { TEXT("PinType"), MeshInput->PinType } }, FVector2D(-850, 0));
		const FCustomizableObjectScriptingPinInfo* SwitchOutput = Switch.Pins.FindByPredicate(
			[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output"); });
		if (!TestNotNull(TEXT("Switch output pin"), SwitchOutput))
		{
			return nullptr;
		}

		Scripting->AddLink(Object, Enum.Name + TEXT(".Enum"), Switch.Name + TEXT(".Switch Parameter"));
		for (const TCHAR* Option : { TEXT("Hat"), TEXT("Cape"), TEXT("Boots") })
		{
			Scripting->AddLink(Object, Mesh.Name + TEXT(".Passthrough Skeletal Mesh"), Switch.Name + TEXT(".") + Option);
		}

		Scripting->AddLink(Object, SwitchOutput->Path, MeshInput->Path);
		const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object);
		Scripting->AddLink(Object, Component.Name + TEXT(".Component"), BaseNode.Name + TEXT(".Components"));
		Scripting->SetNodeProperties(Object, BaseNode.Name, { { TEXT("States"),
			TEXT("((Name=\"Default\"),(Name=\"Mesh Selection\",RuntimeParameters=(\"Body Mesh\")))") } });

		return CompileNow(Object) ? Object : nullptr;
	}


	const FCustomizableObjectScriptingInstanceParameterInfo* FindInstanceParameter(const FCustomizableObjectScriptingInstanceInfo& Info, const FString& Name) const
	{
		return Info.Parameters.FindByPredicate([&](const FCustomizableObjectScriptingInstanceParameterInfo& Parameter) { return Parameter.Name == Name; });
	}


	USkeletalMesh* LoadSkeletalCube() const
	{
		return LoadObject<USkeletalMesh>(nullptr, SkeletalCubeMesh);
	}


	const TCHAR* SkeletalCubeMesh = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");

END_DEFINE_SPEC(FCustomizableObjectScriptingSubsystemSpec)

void FCustomizableObjectScriptingSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Scripting = GEditor ? GEditor->GetEditorSubsystem<UCustomizableObjectScriptingSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Scripting);
		// /Game: the subsystem only accepts mounted content roots, which /Temp is not
		Folder = TEXT("/Game/MutableScriptingTests/T") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	});

	AfterEach([this]()
	{
		// Unchecked: the reference check of ForceDeleteObjects loads every Customizable Object of the project. Nothing can
		// reference these objects, which were never saved
		TArray<UObject*> Assets;
		for (const TWeakObjectPtr<UObject>& Object : ObjectsToDelete)
		{
			if (!Object.IsValid())
			{
				continue;
			}

			if (Object->IsAsset())
			{
				Assets.AddUnique(Object.Get());
			}
			else
			{
				Object->ClearFlags(RF_Public | RF_Standalone);
				Object->MarkAsGarbage();
			}
		}

		if (!Assets.IsEmpty())
		{
			ObjectTools::DeleteObjectsUnchecked(Assets);
		}

		ObjectsToDelete.Reset();

		for (const FTSTicker::FDelegateHandle& Ticker : Tickers)
		{
			FTSTicker::RemoveTicker(Ticker);
		}

		Tickers.Reset();

		// Deleting saved assets (e.g. baked ones) leaves their folders on disk
		IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(Folder + TEXT("/")), /*RequireExists*/ false, /*Tree*/ true);
		IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(FPackageName::GetLongPackagePath(Folder) + TEXT("/")), /*RequireExists*/ false, /*Tree*/ false);
	});

	Describe(TEXT("Toolset"), [this]()
	{
		It(TEXT("dispatches tools on the subsystem instance"), [this]()
		{
			const UCustomizableObjectScriptingSubsystem* DefaultObject = GetDefault<UCustomizableObjectScriptingSubsystem>();
			TestTrue(TEXT("UsesInstanceDispatch"), DefaultObject->UsesInstanceDispatch());
			TestTrue(TEXT("ResolveToolDispatchTarget, called on the class default object, returns the live subsystem"),
				DefaultObject->ResolveToolDispatchTarget() == Scripting);
		});
	});

	Describe(TEXT("CreateCustomizableObject"), [this]()
	{
		It(TEXT("creates an object whose graph holds its base Object node"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Create"));
			if (!TestNotNull(TEXT("Object"), Object))
			{
				return;
			}

			TestEqual(TEXT("Package"), GetPackageName(Object), Folder / TEXT("CO_Create"));
			const FCustomizableObjectScriptingGraphInfo Graph = Scripting->GetGraphInfo(Object);
			TestEqual(TEXT("Node count"), Graph.Nodes.Num(), 1);
			TestTrue(TEXT("Base Object node has a Components input"), FindPin(GetBaseNode(Object), TEXT("Components"), TEXT("Input")) != nullptr);
		});

		It(TEXT("raises when the path is taken, and makes a unique name on request"), [this]()
		{
			UCustomizableObject* First = CreateObject(TEXT("CO_Taken"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"));
			TestNull(TEXT("Second object at a taken path"), CreateObject(TEXT("CO_Taken")));

			// Named by IAssetTools::CreateUniqueAssetName, as the content browser does (e.g. "CO_Taken1")
			UCustomizableObject* Unique = CreateObject(TEXT("CO_Taken"), /*bMakeUniqueName*/ true);
			TestNotNull(TEXT("First"), First);
			TestNotNull(TEXT("Unique"), Unique);
			TestTrue(TEXT("Unique package next to the taken one"), Unique && Unique != First
				&& GetPackageName(Unique).StartsWith(Folder / TEXT("CO_Taken")) && GetPackageName(Unique) != Folder / TEXT("CO_Taken"));
		});

		It(TEXT("keeps a long trailing number, which IAssetTools::CreateUniqueAssetName would overflow"), [this]()
		{
			const FString Name = TEXT("CO_1760000000000");
			TestEqual(TEXT("Requested name"), GetPackageName(CreateObject(Name)), Folder / Name);
			TestEqual(TEXT("Unique name"), GetPackageName(CreateObject(Name, /*bMakeUniqueName*/ true)), Folder / (Name + TEXT("_2")));
			TestEqual(TEXT("Next unique name"), GetPackageName(CreateObject(Name, /*bMakeUniqueName*/ true)), Folder / (Name + TEXT("_3")));
		});

		It(TEXT("sees a name taken by an object only in memory, which the asset registry does not know"), [this]()
		{
			// As a transient asset: in a package, but transient, so not an asset (UObject::IsAsset) that the asset registry,
			// and so IAssetTools::CreateUniqueAssetName, can see
			const FString PackageName = Folder / TEXT("CO_InMemory");
			UPackage* Package = CreatePackage(*PackageName);
			UCustomizableObject* InMemory = NewObject<UCustomizableObject>(Package, TEXT("CO_InMemory"), RF_Public | RF_Standalone | RF_Transient);
			ObjectsToDelete.Add(InMemory);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"));
			TestNull(TEXT("Object at the in-memory object's path"), CreateObject(TEXT("CO_InMemory")));
			// Once the asset registry has loaded, IAssetTools::CreateUniqueAssetName misses the object and the subsystem adds "_2";
			// while it is loading (e.g. a commandlet), CreateUniqueAssetName finds it with LoadObject and adds a number itself
			const UCustomizableObject* Unique = CreateObject(TEXT("CO_InMemory"), /*bMakeUniqueName*/ true);
			TestTrue(TEXT("Unique object next to the in-memory one"), Unique && Unique != InMemory
				&& GetPackageName(Unique).StartsWith(PackageName) && GetPackageName(Unique) != PackageName);
			TestTrue(TEXT("In-memory object untouched"), IsValid(InMemory) && InMemory->GetPackage() == Package);
		});

		It(TEXT("raises on an invalid path"), [this]()
		{
			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Invalid asset path"));
			TestNull(TEXT("Object"), Scripting->CreateCustomizableObject(TEXT("NoRoot"), nullptr, FString(), false));
		});
	});

	Describe(TEXT("Hierarchy"), [this]()
	{
		It(TEXT("attaches a child to a Group node of its parent, by group name, and detaches it"), [this]()
		{
			UCustomizableObject* Parent = CreateObject(TEXT("CO_Parent"));
			const FCustomizableObjectScriptingNodeInfo Group = Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"),
				{ { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			if (!TestFalse(TEXT("Group node added"), Group.Name.IsEmpty()))
			{
				return;
			}

			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_Child"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);
			FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(Child);
			TestTrue(TEXT("Parent"), Info.ParentObject == Parent);
			TestEqual(TEXT("Parent group node"), Info.ParentGroupNode, Group.Name);

			Scripting->SetParentObject(Child, nullptr, FString());
			Info = Scripting->GetCustomizableObjectInfo(Child);
			TestTrue(TEXT("Root again"), Info.ParentObject == nullptr);

			// The node name is accepted as well as the group name
			Scripting->SetParentObject(Child, Parent, Group.Name);
			TestTrue(TEXT("Attached by node name"), Scripting->GetCustomizableObjectInfo(Child).ParentObject == Parent);
		});

		It(TEXT("raises on a missing Group node, a missing group name and a cycle"), [this]()
		{
			UCustomizableObject* Parent = CreateObject(TEXT("CO_Parent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_Child"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);

			AddExpectedErrorPlain(TEXT("[NotFound:ParentGroupNode]"));
			Scripting->SetParentObject(Child, Parent, TEXT("NoSuchGroup"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:ParentGroupNode]"));
			Scripting->SetParentObject(Child, Parent, FString());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:ParentObject]"));
			Scripting->SetParentObject(Parent, Child, TEXT("Body"));
			TestTrue(TEXT("Parent stays a root"), Scripting->GetCustomizableObjectInfo(Parent).ParentObject == nullptr);
		});

		It(TEXT("does not set the parent through the base node's properties, which skip the checks of SetParentObject"), [this]()
		{
			// The base Object node's details panel hides ParentObject and ParentObjectGroupId for its own parent picker
			UCustomizableObject* Parent = CreateObject(TEXT("CO_Parent"));
			UCustomizableObject* Object = CreateObject(TEXT("CO_NotByProperty"));
			const FCustomizableObjectScriptingNodeInfo Base = Scripting->GetNodeInfo(Object, GetBaseNode(Object).Name);
			TestNull(TEXT("ParentObject not listed"), FindProperty(Base.Properties, TEXT("ParentObject")));
			TestNull(TEXT("ParentObjectGroupId not listed"), FindProperty(Base.Properties, TEXT("ParentObjectGroupId")));

			AddExpectedErrorPlain(TEXT("[NotFound:Properties]"));
			Scripting->SetNodeProperties(Object, Base.Name, { { TEXT("ParentObject"), Parent->GetPathName() } });
			TestTrue(TEXT("Still a root"), Scripting->GetCustomizableObjectInfo(Object).ParentObject == nullptr);
		});

		It(TEXT("refuses to compile a chain of parents that loops, which the base node's parent picker can make, instead of crashing"), [this]()
		{
			// The picker (UCustomizableObjectNodeObject::SetParentObject) only refuses the object itself: set the parent's own
			// parent to its child as it does. Building a compile request dereferenced the missing root (GetCompilationOptions)
			UCustomizableObject* Parent = CreateObject(TEXT("CO_Parent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_Child"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);
			UCustomizableObjectNodeObject* ParentBase = GetRootNode(Parent);
			if (!TestNotNull(TEXT("Parent base node"), ParentBase) || !TestNotNull(TEXT("Child"), Child))
			{
				return;
			}

			ParentBase->ParentObject = Child;
			Parent->GetPrivate()->SetIsChildObject(true);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Object] Customizable Object '"));
			const UCustomizableObjectScriptingCompileAsyncResult* AsyncResult = Scripting->CompileCustomizableObject(Parent, /*bGatherReferences*/ false);
			TestTrue(TEXT("Not compiled: the result has the error"), AsyncResult && AsyncResult->Error.StartsWith(TEXT("[InvalidArgument:Object]")));

			// Every compilation, e.g. the editor's or an instance update's automatic one, builds its options without a root
			const FCompilationOptions Options = GetCompilationOptions(*Parent);
			TestNull(TEXT("No root: the default options"), Options.TargetPlatform);

			ParentBase->ParentObject = nullptr;
			Parent->GetPrivate()->SetIsChildObject(false);
		});
	});

	Describe(TEXT("ObjectProperties"), [this]()
	{
		It(TEXT("reads and sets the settings of a root object, as its details panel does, in one undo step"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Settings"));
			FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(Object);
			TestEqual(TEXT("Legacy layouts off by default"), GetObjectPropertyValue(Info, TEXT("bUseLegacyLayouts")), FString(TEXT("False")));
			TestEqual(TEXT("Default compile type"), GetObjectPropertyValue(Info, TEXT("MeshCompileType")), FString(TEXT("LocalAndChildren")));
			TestTrue(TEXT("Root-only setting listed"), HasObjectProperty(Info, TEXT("bEnableMeshCache")));
			TestFalse(TEXT("Child-only setting not listed"), HasObjectProperty(Info, TEXT("VersionStruct")));
			TestFalse(TEXT("Hidden setting not listed"), HasObjectProperty(Info, TEXT("PopulationClassTags")));

			Info = Scripting->SetCustomizableObjectProperties(Object, { { TEXT("bUseLegacyLayouts"), TEXT("True") }, { TEXT("MeshCompileType"), TEXT("Full") } });
			TestEqual(TEXT("Legacy layouts set"), GetObjectPropertyValue(Info, TEXT("bUseLegacyLayouts")), FString(TEXT("True")));
			TestEqual(TEXT("Compile type set"), GetObjectPropertyValue(Info, TEXT("MeshCompileType")), FString(TEXT("Full")));
			const FCustomizableObjectScriptingPropertyInfo* LegacyLayouts = FindProperty(Info.Properties, TEXT("bUseLegacyLayouts"));
			const FCustomizableObjectScriptingPropertyInfo* MeshCache = FindProperty(Info.Properties, TEXT("bEnableMeshCache"));
			TestTrue(TEXT("Set setting modified"), LegacyLayouts && LegacyLayouts->bIsModified);
			TestTrue(TEXT("Other setting not modified"), MeshCache && !MeshCache->bIsModified);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			Info = Scripting->GetCustomizableObjectInfo(Object);
			TestEqual(TEXT("Legacy layouts undone"), GetObjectPropertyValue(Info, TEXT("bUseLegacyLayouts")), FString(TEXT("False")));
			TestEqual(TEXT("Compile type undone"), GetObjectPropertyValue(Info, TEXT("MeshCompileType")), FString(TEXT("LocalAndChildren")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties]"));
			Scripting->SetCustomizableObjectProperties(Object, {});

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties]"));
			Scripting->SetCustomizableObjectProperties(Object, { { TEXT("bUseLegacyLayouts"), TEXT("True") }, { TEXT("MeshCompileType"), TEXT("NoSuchType") } });
			TestEqual(TEXT("Nothing set when one value is invalid"), GetObjectPropertyValue(Scripting->GetCustomizableObjectInfo(Object), TEXT("bUseLegacyLayouts")),
				FString(TEXT("False")));
		});

		It(TEXT("reads and sets the compile options of a root object, as its Compile Options menu does, in one undo step"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CompileOptions"));
			FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(Object);
			TestEqual(TEXT("Default optimization"), GetObjectPropertyValue(Info, TEXT("OptimizationLevel")), FString(TEXT("Maximum")));
			TestEqual(TEXT("Default texture compression"), GetObjectPropertyValue(Info, TEXT("TextureCompression")), FString(TEXT("Fast")));

			Info = Scripting->SetCustomizableObjectProperties(Object, { { TEXT("OptimizationLevel"), TEXT("None") }, { TEXT("TextureCompression"), TEXT("HighQuality") },
				{ TEXT("bUseLegacyLayouts"), TEXT("True") } });
			TestEqual(TEXT("Optimization set"), GetObjectPropertyValue(Info, TEXT("OptimizationLevel")), FString(TEXT("None")));
			TestEqual(TEXT("Texture compression set"), GetObjectPropertyValue(Info, TEXT("TextureCompression")), FString(TEXT("HighQuality")));
			TestEqual(TEXT("Other setting set in the same call"), GetObjectPropertyValue(Info, TEXT("bUseLegacyLayouts")), FString(TEXT("True")));
			const FCustomizableObjectScriptingPropertyInfo* Optimization = FindProperty(Info.Properties, TEXT("OptimizationLevel"));
			TestTrue(TEXT("Optimization modified"), Optimization && Optimization->bIsModified);

			// What the compilation reads (GetCompilationOptions)
			TestEqual(TEXT("Stored optimization"), Object->GetPrivate()->OptimizationLevel, 0);
			TestTrue(TEXT("Stored texture compression"), Object->GetPrivate()->TextureCompression == ECustomizableObjectTextureCompression::HighQuality);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			Info = Scripting->GetCustomizableObjectInfo(Object);
			TestEqual(TEXT("Optimization undone"), GetObjectPropertyValue(Info, TEXT("OptimizationLevel")), FString(TEXT("Maximum")));
			TestEqual(TEXT("Texture compression undone"), GetObjectPropertyValue(Info, TEXT("TextureCompression")), FString(TEXT("Fast")));
			TestEqual(TEXT("Other setting undone"), GetObjectPropertyValue(Info, TEXT("bUseLegacyLayouts")), FString(TEXT("False")));

			// Minimal is deprecated: only the menu's values are accepted
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] 'Minimal' is not a valid value for property 'OptimizationLevel'. Values: None, Maximum."));
			Scripting->SetCustomizableObjectProperties(Object, { { TEXT("OptimizationLevel"), TEXT("Minimal") } });

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] 'Best' is not a valid value for property 'TextureCompression'. Values: None, Fast, HighQuality."));
			Scripting->SetCustomizableObjectProperties(Object, { { TEXT("OptimizationLevel"), TEXT("None") }, { TEXT("TextureCompression"), TEXT("Best") } });
			TestEqual(TEXT("Nothing set when one value is invalid"), GetObjectPropertyValue(Scripting->GetCustomizableObjectInfo(Object), TEXT("OptimizationLevel")),
				FString(TEXT("Maximum")));

			// The error lists the compile options with the other settings
			AddExpectedErrorPlain(TEXT("OptimizationLevel, TextureCompression"));
			Scripting->SetCustomizableObjectProperties(Object, { { TEXT("NoSuchSetting"), TEXT("1") } });
		});

		It(TEXT("lists and sets only a child object's own settings, and refuses the root-only ones"), [this]()
		{
			UCustomizableObject* Parent = CreateObject(TEXT("CO_Parent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_Child"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);
			UCustomizableObject* Sibling = Scripting->CreateCustomizableObject(Folder / TEXT("CO_Sibling"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Sibling);

			FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(Child);
			TestFalse(TEXT("Root-only setting not listed"), HasObjectProperty(Info, TEXT("bUseLegacyLayouts")));
			TestTrue(TEXT("Child-only setting listed"), HasObjectProperty(Info, TEXT("VersionStruct")));

			// A child compiles with its root's compile options, and with the objects of its working set
			Info = Scripting->SetCustomizableObjectProperties(Child, { { TEXT("MeshCompileType"), TEXT("AddWorkingSetAndChildren") },
				{ TEXT("WorkingSet"), FString::Printf(TEXT("(\"%s\")"), *Sibling->GetPathName()) } });
			TestEqual(TEXT("Compile type set"), GetObjectPropertyValue(Info, TEXT("MeshCompileType")), FString(TEXT("AddWorkingSetAndChildren")));
			TestTrue(TEXT("Working set set"), GetObjectPropertyValue(Info, TEXT("WorkingSet")).Contains(Sibling->GetPathName()));

			AddExpectedErrorPlain(TEXT("[NotFound:Properties] Child object 'CO_Child' has no settable property 'bUseLegacyLayouts'"));
			Scripting->SetCustomizableObjectProperties(Child, { { TEXT("bUseLegacyLayouts"), TEXT("True") } });

			TestFalse(TEXT("Compile options not listed"), HasObjectProperty(Info, TEXT("OptimizationLevel")) || HasObjectProperty(Info, TEXT("TextureCompression")));
			AddExpectedErrorPlain(TEXT("[NotFound:Properties] Child object 'CO_Child' has no settable property 'OptimizationLevel'"));
			Scripting->SetCustomizableObjectProperties(Child, { { TEXT("OptimizationLevel"), TEXT("None") } });
		});
	});

	Describe(TEXT("Permissions"), [this]()
	{
		It(TEXT("refuses asset references the project's asset reference policy does not allow, as the editor's asset pickers do"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Object = CreateObject(TEXT("CO_ReferencePolicy"));
			const FString Mesh = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, 0));
			FScopedRefusingReferencePolicy Policy(TEXT("SkeletalCube"));

			// A soft reference: a mesh parameter's default value
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Property 'DefaultValue' references '/Engine/EngineMeshes/SkeletalCube.SkeletalCube'"));
			TestTrue(TEXT("AddNode refused"), Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMeshParameter"),
				{ { TEXT("DefaultValue"), Mesh } }, FVector2D(-800, 0)).Name.IsEmpty());
			TestEqual(TEXT("Nothing added"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);

			// A hard reference: a component's reference mesh
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Property 'ReferenceSkeletalMesh' references"));
			Scripting->SetNodeProperties(Object, Component.Name, { { TEXT("ReferenceSkeletalMesh"), Mesh } });
			TestEqual(TEXT("Reference mesh unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Component.Name), TEXT("ReferenceSkeletalMesh")), FString(TEXT("None")));

			// The same mesh is accepted under a policy that allows it
			{
				FScopedRefusingReferencePolicy OtherPolicy(TEXT("NoSuchAsset"));
				const FCustomizableObjectScriptingNodeInfo Set = Scripting->SetNodeProperties(Object, Component.Name, { { TEXT("ReferenceSkeletalMesh"), Mesh } });
				TestTrue(TEXT("Allowed reference set"), GetPropertyValue(Set, TEXT("ReferenceSkeletalMesh")).Contains(Mesh));
			}
		});

		It(TEXT("refuses a parent or an External Pin source the project's asset reference policy does not allow"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Parent = CreateObject(TEXT("CO_PolicyParent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = CreateObject(TEXT("CO_PolicyChild"));
			const FCustomizableObjectScriptingNodeInfo ExternalPin = Scripting->AddNode(Child, TEXT("UCustomizableObjectNodeExternalPin"), {}, FVector2D(-400, 0));
			FScopedRefusingReferencePolicy Policy(TEXT("CO_PolicyParent"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:ParentObject]"));
			Scripting->SetParentObject(Child, Parent, TEXT("Body"));
			TestTrue(TEXT("Child stays a root"), Scripting->GetCustomizableObjectInfo(Child).ParentObject == nullptr);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:ParentObject]"));
			TestTrue(TEXT("Child of a refused parent not created"), Scripting->CreateCustomizableObject(Folder / TEXT("CO_PolicyNewChild"), Parent, TEXT("Body"), false) == nullptr);

			const FString SourceBefore = Scripting->GetNodeInfo(Child, ExternalPin.Name).ExternalPinSourceObject;
			AddExpectedErrorPlain(TEXT("[InvalidArgument:SourceObject]"));
			Scripting->SetExternalPinSource(Child, ExternalPin.Name, Parent, FString());
			TestEqual(TEXT("Source unchanged"), Scripting->GetNodeInfo(Child, ExternalPin.Name).ExternalPinSourceObject, SourceBefore);
		});

		It(TEXT("accepts the pin references a Texture Layer's Layers copy from another object, which are not asset references"), [this]()
		{
			// As recreating an object copies each node's properties: the layers name the pins of the source's node (weak references)
			UCustomizableObject* Source = CreateObject(TEXT("CO_LayersSource"));
			const FCustomizableObjectScriptingNodeInfo SourceNode = Scripting->AddNode(Source, TEXT("UCustomizableObjectNodeTextureLayer"),
				{ { TEXT("Layers"), TEXT("((Effect=COTLE_MULTIPLY))") } }, FVector2D(-400, 0));
			const FString Layers = GetPropertyValue(SourceNode, TEXT("Layers"));
			TestTrue(TEXT("Layers name the source node"), Layers.Contains(Source->GetPathName()));

			UCustomizableObject* Object = CreateObject(TEXT("CO_LayersCopy"));
			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTextureLayer"), { { TEXT("Layers"), Layers } }, FVector2D(-400, 0));
			TestFalse(TEXT("Copied layers accepted"), Node.Name.IsEmpty());
			TestTrue(TEXT("Layer input built"), FindPin(Node, TEXT("Layer 0"), TEXT("Input")) != nullptr);
			TestFalse(TEXT("Layers point at the copy's node"), GetPropertyValue(Node, TEXT("Layers")).Contains(Source->GetPathName()));
		});

		It(TEXT("does not find objects in folders the user cannot see, as the content browser does"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Object = CreateObject(TEXT("CO_Hidden"));
			{
				FScopedHiddenFolder Hidden(Folder);

				AddExpectedErrorPlain(TEXT("[NotFound:ObjectOrMacro]"));
				TestEqual(TEXT("Graph not read"), Scripting->GetGraphInfo(Object).Nodes.Num(), 0);

				AddExpectedErrorPlain(TEXT("[NotFound:AssetPath]"));
				Scripting->DeleteCustomizableObject(Object->GetPathName());
			}

			TestEqual(TEXT("Read once visible again"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});

		It(TEXT("reads but does not edit, create in or delete from folders the user cannot write to, as the content browser does"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Object = CreateObject(TEXT("CO_ReadOnly"));
			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				TestEqual(TEXT("Graph read"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);

				AddExpectedErrorPlain(TEXT("[ReadOnly:ObjectOrMacro] Asset '"));
				TestTrue(TEXT("Node not added"), Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeFloatParameter"), {}, FVector2D::ZeroVector).Name.IsEmpty());

				AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath] Folder '"));
				TestNull(TEXT("Object not created"), Scripting->CreateCustomizableObject(Folder / TEXT("CO_ReadOnlyNew"), nullptr, FString(), false));

				AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath] Asset '"));
				Scripting->DeleteCustomizableObject(GetPackageName(Object));
				TestNotNull(TEXT("Object not deleted"), FindObject<UCustomizableObject>(nullptr, *Object->GetPathName()));
			}

			TestEqual(TEXT("Only the base node"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});
	});

	Describe(TEXT("DeleteCustomizableObject"), [this]()
	{
		It(TEXT("deletes the asset"), [this]()
		{
			const UCustomizableObject* Object = CreateObject(TEXT("CO_Delete"));
			const FString PackageName = GetPackageName(Object);
			Scripting->DeleteCustomizableObject(PackageName);
			TestNull(TEXT("Object after deletion"), FindObject<UCustomizableObject>(nullptr, *(PackageName + TEXT(".CO_Delete"))));
		});

		It(TEXT("raises on a missing asset"), [this]()
		{
			AddExpectedErrorPlain(TEXT("[NotFound:AssetPath]"));
			Scripting->DeleteCustomizableObject(Folder / TEXT("CO_Missing"));
		});

		It(TEXT("refuses to delete an object other assets still reference, e.g. its unsaved child, rather than clearing their references"), [this]()
		{
			// UEditorAssetSubsystem::DeleteAsset force-deletes, setting the references to the asset to null (the child's parent)
			UCustomizableObject* Parent = CreateObject(TEXT("CO_ReferencedParent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_ReferencingChild"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);
			const FString ParentPath = Parent->GetPathName();

			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Asset '"));
			Scripting->DeleteCustomizableObject(GetPackageName(Parent));
			TestNotNull(TEXT("Parent kept"), FindObject<UCustomizableObject>(nullptr, *ParentPath));
			TestTrue(TEXT("Child keeps its parent"), Scripting->GetCustomizableObjectInfo(Child).ParentObject == Parent);

			// Deleted once nothing references it
			Scripting->DeleteCustomizableObject(GetPackageName(Child));
			Scripting->DeleteCustomizableObject(GetPackageName(Parent));
			TestNull(TEXT("Parent deleted"), FindObject<UCustomizableObject>(nullptr, *ParentPath));
		});

		It(TEXT("raises on an asset that is not a Customizable Object, and keeps it"), [this]()
		{
			UPackage* Package = CreatePackage(*(Folder / TEXT("LODS_NotACustomizableObject")));
			USkeletalMeshLODSettings* LODSettings = NewObject<USkeletalMeshLODSettings>(Package, TEXT("LODS_NotACustomizableObject"), RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(LODSettings);
			ObjectsToDelete.Add(LODSettings);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath]"));
			Scripting->DeleteCustomizableObject(Package->GetName());
			TestNotNull(TEXT("Asset kept"), FindObject<USkeletalMeshLODSettings>(Package, TEXT("LODS_NotACustomizableObject")));
		});
	});

	Describe(TEXT("CompileCustomizableObject"), [this]()
	{
		LatentIt(TEXT("compiles in the background, and completes with the compiler's result and the compiled object's components and states"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Compile"));
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, -300));
			const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Components = FindPin(BaseNode, TEXT("Components"), TEXT("Input"));
			const FCustomizableObjectScriptingPinInfo* Output = Component.Pins.FindByPredicate(
				[&](const FCustomizableObjectScriptingPinInfo& Pin) { return Components && Pin.Direction == TEXT("Output") && Pin.PinType == Components->PinType; });
			if (!TestNotNull(TEXT("Component output pin"), Output))
			{
				Done.Execute();
				return;
			}

			Scripting->AddLink(Object, Output->Path, Components->Path);

			CompileAsync(Object, Done, [this, WeakObject = TWeakObjectPtr<UCustomizableObject>(Object)](const UCustomizableObjectScriptingCompileAsyncResult& AsyncResult)
			{
				TestEqual(TEXT("Result"), AsyncResult.Value.Result, FString(TEXT("Success")));
				TestTrue(TEXT("No errors"), AsyncResult.Value.Errors.IsEmpty());
				TestTrue(TEXT("Compiled"), AsyncResult.Value.bIsCompiled);

				const FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(WeakObject.Get());
				TestTrue(TEXT("Object compiled"), Info.bIsCompiled);
				TestEqual(TEXT("Components"), Info.Components.Num(), 1);
				TestTrue(TEXT("States"), !Info.States.IsEmpty());
			});
		});

		LatentIt(TEXT("completes with the compiled states, their runtime parameters and settings"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			// A component whose mesh is a Skeletal Mesh Parameter, and a state holding that parameter without mesh streaming
			const FString Mesh = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");
			UCustomizableObject* Object = CreateObject(TEXT("CO_States"));
			const FCustomizableObjectScriptingNodeInfo Parameter = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMeshParameter"),
				{ { TEXT("ParameterName"), TEXT("Body Mesh") }, { TEXT("DefaultValue"), Mesh }, { TEXT("ReferenceValue"), Mesh } }, FVector2D(-900, 0));
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"),
				{ { TEXT("ReferenceSkeletalMesh"), Mesh } }, FVector2D(-450, 0));
			const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object);
			Scripting->AddLink(Object, Parameter.Name + TEXT(".Passthrough Skeletal Mesh"), Component.Name + TEXT(".Passthrough Skeletal Mesh"));
			Scripting->AddLink(Object, Component.Name + TEXT(".Component"), BaseNode.Name + TEXT(".Components"));
			Scripting->SetNodeProperties(Object, BaseNode.Name, { { TEXT("States"),
				TEXT("((Name=\"Default\"),(Name=\"Mesh Selection\",RuntimeParameters=(\"Body Mesh\"),bDisableMeshStreaming=True))") } });

			CompileAsync(Object, Done, [this, WeakObject = TWeakObjectPtr<UCustomizableObject>(Object)](const UCustomizableObjectScriptingCompileAsyncResult& AsyncResult)
			{
				if (!TestEqual(TEXT("Result"), AsyncResult.Value.Result, FString(TEXT("Success"))))
				{
					return;
				}

				const FCustomizableObjectScriptingObjectInfo Info = Scripting->GetCustomizableObjectInfo(WeakObject.Get());
				TestTrue(TEXT("Body Mesh parameter"), Info.Parameters.ContainsByPredicate(
					[](const FCustomizableObjectScriptingParameterInfo& ParameterInfo) { return ParameterInfo.Name == TEXT("Body Mesh"); }));
				const FCustomizableObjectScriptingStateInfo* Default = Info.States.FindByPredicate(
					[](const FCustomizableObjectScriptingStateInfo& State) { return State.Name == TEXT("Default"); });
				const FCustomizableObjectScriptingStateInfo* Selection = Info.States.FindByPredicate(
					[](const FCustomizableObjectScriptingStateInfo& State) { return State.Name == TEXT("Mesh Selection"); });
				TestEqual(TEXT("State count"), Info.States.Num(), 2);
				TestTrue(TEXT("Default state keeps mesh streaming, without runtime parameters"), Default && !Default->bDisableMeshStreaming && Default->RuntimeParameters.IsEmpty());
				TestTrue(TEXT("Mesh Selection state disables mesh streaming"), Selection && Selection->bDisableMeshStreaming && !Selection->bDisableTextureStreaming);
				TestTrue(TEXT("Mesh Selection state holds the parameter"), Selection && Selection->RuntimeParameters == TArray<FString>{ TEXT("Body Mesh") });
			});
		});

		It(TEXT("fails at once while Mutable is disabled, as its requests would not be compiled until it is enabled again"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_MutableDisabled"));
			IConsoleVariable* Enabled = IConsoleManager::Get().FindConsoleVariable(TEXT("Mutable.Enabled"));
			if (!TestNotNull(TEXT("Mutable.Enabled"), Enabled))
			{
				return;
			}

			const bool bWasEnabled = Enabled->GetBool();
			Enabled->Set(false, ECVF_SetByConsole);
			AddExpectedErrorPlain(TEXT("[OperationFailed:Object] Mutable is disabled (Mutable.Enabled): Customizable Objects cannot be compiled."));
			const TStrongObjectPtr<UCustomizableObjectScriptingCompileAsyncResult> AsyncResult(Scripting->CompileCustomizableObject(Object));
			Enabled->Set(bWasEnabled, ECVF_SetByConsole);

			TestTrue(TEXT("The result has the error"), AsyncResult.IsValid() && AsyncResult->Error.StartsWith(TEXT("[OperationFailed:Object] Mutable is disabled")));
		});

		LatentIt(TEXT("completes with an error if the object is deleted before it compiles"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_DeletedBeforeCompiling"));
			const FString PackageName = GetPackageName(Object);
			// Held before deleting the object: the deletion collects garbage, and the request may end during it, releasing the result
			const TStrongObjectPtr<UCustomizableObjectScriptingCompileAsyncResult> AsyncResult(Scripting->CompileCustomizableObject(Object));
			if (!TestTrue(TEXT("Async result"), AsyncResult.IsValid()) || !TestFalse(TEXT("Queued"), AsyncResult->bIsComplete))
			{
				Done.Execute();
				return;
			}

			Scripting->DeleteCustomizableObject(PackageName);

			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, StrongResult = AsyncResult](float)
			{
				if (!StrongResult->bIsComplete)
				{
					return true;
				}

				TestTrue(TEXT("Completed with the error"), StrongResult->Error.StartsWith(TEXT("[OperationFailed:Object]")) && StrongResult->Error.Contains(TEXT("deleted or unloaded")));
				Done.Execute();
				return false;
			}));
		});

		It(TEXT("raises without an object, and returns the error as the result"), [this]()
		{
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Object]"));
			const UCustomizableObjectScriptingCompileAsyncResult* AsyncResult = Scripting->CompileCustomizableObject(nullptr, false);
			TestTrue(TEXT("The result has the error"), AsyncResult && AsyncResult->Error.StartsWith(TEXT("[InvalidArgument:Object]")));
		});
	});

	Describe(TEXT("NodeTypes"), [this]()
	{
		It(TEXT("lists node types, and filters out experimental and deprecated ones on request"), [this]()
		{
			const TArray<FCustomizableObjectScriptingNodeTypeInfo> All = Scripting->ListNodeTypes(FString(), false);
			const TArray<FCustomizableObjectScriptingNodeTypeInfo> Common = Scripting->ListNodeTypes(FString(), true);
			TestTrue(TEXT("Common types"), !Common.IsEmpty() && Common.Num() <= All.Num());
			TestTrue(TEXT("No experimental or deprecated common type"), !Common.ContainsByPredicate(
				[](const FCustomizableObjectScriptingNodeTypeInfo& Type) { return Type.bIsExperimental || Type.bIsDeprecated; }));
			TestTrue(TEXT("Filter"), Scripting->ListNodeTypes(TEXT("FloatParameter"), true).ContainsByPredicate(
				[](const FCustomizableObjectScriptingNodeTypeInfo& Type) { return Type.NodeType == TEXT("UCustomizableObjectNodeFloatParameter"); }));
		});

		It(TEXT("gives node types the graph editor's context menu categories"), [this]()
		{
			// The schema lists most node types under categories of its own: UCustomizableObjectNode::ShouldAddToContextMenu
			// only gives the category of extension nodes
			const TArray<FCustomizableObjectScriptingNodeTypeInfo> Common = Scripting->ListNodeTypes(FString(), true);
			for (const TCHAR* NodeType : { TEXT("UCustomizableObjectNodeFloatParameter"), TEXT("UCONodeComponentSkeletalMesh") })
			{
				const FCustomizableObjectScriptingNodeTypeInfo* Type = Common.FindByPredicate(
					[NodeType](const FCustomizableObjectScriptingNodeTypeInfo& Info) { return Info.NodeType == NodeType; });
				TestTrue(FString::Printf(TEXT("%s has a category"), NodeType), Type && !Type->Category.IsEmpty());
			}

			TestFalse(TEXT("GetNodeTypeInfo category"), Scripting->GetNodeTypeInfo(TEXT("UCustomizableObjectNodeFloatParameter")).Category.IsEmpty());
		});

		It(TEXT("tells the node types the context menu offers, and lists only those as common"), [this]()
		{
			const TArray<FCustomizableObjectScriptingNodeTypeInfo> All = Scripting->ListNodeTypes(FString(), false);
			auto Find = [&All](const TCHAR* NodeType)
			{
				return All.FindByPredicate([NodeType](const FCustomizableObjectScriptingNodeTypeInfo& Info) { return Info.NodeType == NodeType; });
			};

			// UCONodeSwitch is in the menu once per pin type; the type-specific switches it replaced are not
			const FCustomizableObjectScriptingNodeTypeInfo* Switch = Find(TEXT("UCONodeSwitch"));
			const FCustomizableObjectScriptingNodeTypeInfo* LegacySwitch = Find(TEXT("UCustomizableObjectNodeFloatSwitch"));
			const FCustomizableObjectScriptingNodeTypeInfo* BaseObject = Find(TEXT("UCustomizableObjectNodeObject"));
			const FCustomizableObjectScriptingNodeTypeInfo* Reroute = Find(TEXT("UCustomizableObjectNodeReroute"));
			TestTrue(TEXT("UCONodeSwitch in the menu"), Switch && Switch->bIsInContextMenu);
			TestTrue(TEXT("Legacy float switch not in the menu"), LegacySwitch && !LegacySwitch->bIsInContextMenu);
			TestTrue(TEXT("Base Object node not in the menu"), BaseObject && !BaseObject->bIsInContextMenu);
			TestTrue(TEXT("Reroute at the menu root"), Reroute && Reroute->bIsInContextMenu && Reroute->Category.IsEmpty());

			const TArray<FCustomizableObjectScriptingNodeTypeInfo> Common = Scripting->ListNodeTypes(FString(), true);
			TestTrue(TEXT("Every common type is in the menu"), !Common.ContainsByPredicate(
				[](const FCustomizableObjectScriptingNodeTypeInfo& Info) { return !Info.bIsInContextMenu; }));
			TestFalse(TEXT("GetNodeTypeInfo, legacy switch"), Scripting->GetNodeTypeInfo(TEXT("UCustomizableObjectNodeFloatSwitch")).bIsInContextMenu);
		});

		It(TEXT("describes a node type with the pins and properties of a new node, including inherited ones"), [this]()
		{
			const FCustomizableObjectScriptingNodeTypeInfo Type = Scripting->GetNodeTypeInfo(TEXT("UCustomizableObjectNodeFloatParameter"));
			TestTrue(TEXT("ParameterName, from UCustomizableObjectNodeParameter"), Type.Properties.ContainsByPredicate(
				[](const FCustomizableObjectScriptingPropertyInfo& Property) { return Property.Name == TEXT("ParameterName"); }));
			TestTrue(TEXT("Output pin"), Type.Pins.ContainsByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output"); }));
		});

		It(TEXT("raises on an unknown node type"), [this]()
		{
			AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
			TestTrue(TEXT("Empty info"), Scripting->GetNodeTypeInfo(TEXT("UNoSuchNode")).NodeType.IsEmpty());
		});
	});

	Describe(TEXT("Nodes"), [this]()
	{
		It(TEXT("adds a node with properties, sets them, moves and removes it"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Nodes"));
			FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);
			TestEqual(TEXT("ParameterName"), GetPropertyValue(Node, TEXT("ParameterName")), FString(TEXT("Height")));
			TestTrue(TEXT("DefaultValue"), GetPropertyValue(Node, TEXT("DefaultValue")).StartsWith(TEXT("0.25")));

			Node = Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("ParameterName"), TEXT("Skin Color") }, { TEXT("DefaultValue"), TEXT("0.75") } });
			TestEqual(TEXT("String with spaces"), GetPropertyValue(Node, TEXT("ParameterName")), FString(TEXT("Skin Color")));
			TestTrue(TEXT("New DefaultValue"), GetPropertyValue(Node, TEXT("DefaultValue")).StartsWith(TEXT("0.75")));

			Node = Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("ParameterName"), FString() } });
			TestEqual(TEXT("Empty string allowed"), GetPropertyValue(Node, TEXT("ParameterName")), FString());

			Scripting->SetNodePosition(Object, Node.Name, FVector2D(-600, 200));
			TestTrue(TEXT("Position"), Scripting->GetNodeInfo(Object, Node.Name).Position.Equals(FVector2D(-600, 200)));

			Scripting->RemoveNodes(Object, { Node.Name });
			TestEqual(TEXT("Node count after removal"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});

		It(TEXT("refuses a second base Object node, as the graph editor's context menu does, but adds Child Object nodes"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_SecondBaseNode"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] The graph already has a base Object node"));
			const FCustomizableObjectScriptingNodeInfo SecondBaseNode = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeObject"), {}, FVector2D::ZeroVector);
			TestTrue(TEXT("Second base Object node refused"), SecondBaseNode.Name.IsEmpty());
			const FCustomizableObjectScriptingGraphInfo GraphInfo = Scripting->GetGraphInfo(Object);
			TestEqual(TEXT("Only the base node"), GraphInfo.Nodes.Num(), 1);

			const FCustomizableObjectScriptingNodeInfo ChildNode = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeObjectChild"), {}, FVector2D::ZeroVector);
			TestFalse(TEXT("Child Object node added"), ChildNode.Name.IsEmpty());
		});

		It(TEXT("refuses an external node without the operation or type it stands for, which the context menu always sets"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ExternalNode"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] A 'UCONodeExternalOperation' node needs the operation or type it stands for"));
			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCONodeExternalOperation"), {}, FVector2D::ZeroVector);
			TestTrue(TEXT("External Operation node refused"), Node.Name.IsEmpty());
			const FCustomizableObjectScriptingGraphInfo GraphInfo = Scripting->GetGraphInfo(Object);
			TestEqual(TEXT("Only the base node"), GraphInfo.Nodes.Num(), 1);
		});

		It(TEXT("removes several nodes and their links as one undo step, as the graph editor's Delete command does"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_RemoveNodes"));
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, -300));
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Components = FindPin(BaseNode, TEXT("Components"), TEXT("Input"));
			const FCustomizableObjectScriptingPinInfo* Output = Component.Pins.FindByPredicate(
				[&](const FCustomizableObjectScriptingPinInfo& Pin) { return Components && Pin.Direction == TEXT("Output") && Pin.PinType == Components->PinType; });
			if (!TestNotNull(TEXT("Component output pin"), Output))
			{
				return;
			}

			Scripting->AddLink(Object, Output->Path, Components->Path);

			Scripting->RemoveNodes(Object, { Component.Name, Parameter.Name });
			const FCustomizableObjectScriptingGraphInfo Removed = Scripting->GetGraphInfo(Object);
			TestEqual(TEXT("Only the base node left"), Removed.Nodes.Num(), 1);
			TestTrue(TEXT("Links removed"), Removed.Links.IsEmpty());

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			const FCustomizableObjectScriptingGraphInfo Restored = Scripting->GetGraphInfo(Object);
			TestEqual(TEXT("Both nodes back after one undo"), Restored.Nodes.Num(), 3);
			TestEqual(TEXT("Link back"), Restored.Links.Num(), 1);
		});

		It(TEXT("removes nothing if any node is not found or cannot be removed"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_RemoveNodesAtomic"));
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);

			AddExpectedErrorPlain(TEXT("[NotFound:NodeNames]"));
			Scripting->RemoveNodes(Object, { Parameter.Name, TEXT("NoSuchNode") });
			TestEqual(TEXT("Nothing removed with an unknown node"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeNames] Node '"));
			Scripting->RemoveNodes(Object, { Parameter.Name, GetBaseNode(Object).Name });
			TestEqual(TEXT("Nothing removed with the base node"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeNames] No node to remove."));
			Scripting->RemoveNodes(Object, {});
		});

		It(TEXT("rejects values that are not entirely valid, and leaves the node unchanged"), [this]()
		{
			// FNumericProperty::ImportText reads "abc" and "" as 0, and "1.5abc" as 1.5, without failing
			UCustomizableObject* Object = CreateObject(TEXT("CO_Values"));
			const FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);
			for (const TCHAR* BadValue : { TEXT("abc"), TEXT("1.5abc"), TEXT("") })
			{
				AddExpectedErrorPlain(FString::Printf(TEXT("[InvalidArgument:Properties] '%s' is not a valid float value"), BadValue));
				TestTrue(FString::Printf(TEXT("'%s' refused"), BadValue),
					Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("DefaultValue"), BadValue } }).Name.IsEmpty());
			}

			TestTrue(TEXT("DefaultValue unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Node.Name), TEXT("DefaultValue")).StartsWith(TEXT("0.25")));
		});

		It(TEXT("sets nothing if any property cannot be set"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Atomic"));
			const FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);
			AddExpectedErrorPlain(TEXT("[NotFound:Properties]"));
			Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("DefaultValue"), TEXT("0.5") }, { TEXT("NoSuchProperty"), TEXT("1") } });
			TestTrue(TEXT("DefaultValue unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Node.Name), TEXT("DefaultValue")).StartsWith(TEXT("0.25")));
		});

		It(TEXT("raises on unknown nodes, unknown types, no properties and the base Object node"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_NodeErrors"));
			const FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);

			AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
			TestTrue(TEXT("Unknown type"), Scripting->AddNode(Object, TEXT("UNoSuchNode"), {}, FVector2D::ZeroVector).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[NotFound:NodeName]"));
			TestTrue(TEXT("Unknown node"), Scripting->GetNodeInfo(Object, TEXT("NoSuchNode")).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties]"));
			Scripting->SetNodeProperties(Object, Node.Name, {});

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeNames]"));
			Scripting->RemoveNodes(Object, { GetBaseNode(Object).Name });
			TestEqual(TEXT("Node count"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);
		});

		It(TEXT("refuses the input and output nodes of a Macro's graph, which crashed the editor without their Macro"), [this]()
		{
			// ListNodeTypes listed UCustomizableObjectNodeTunnel, and adding it dereferenced its null ParentMacro
			TestFalse(TEXT("Tunnel not listed"), Scripting->ListNodeTypes(TEXT("Tunnel"), /*bOnlyRecommended*/ false).ContainsByPredicate(
				[](const FCustomizableObjectScriptingNodeTypeInfo& Info) { return Info.NodeType == TEXT("UCustomizableObjectNodeTunnel"); }));

			UCustomizableObject* Object = CreateObject(TEXT("CO_TunnelNode"));
			AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
			TestTrue(TEXT("Tunnel refused"), Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTunnel"), {}, FVector2D::ZeroVector).Name.IsEmpty());
			TestEqual(TEXT("Only the base node"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});

		It(TEXT("rejects a reference to an object private to another object's package, which could not be saved"), [this]()
		{
			// Private as the LOD settings the Skeletal Mesh Object Make fixup creates in the root object (LODSettings_V2)
			UCustomizableObject* Source = CreateObject(TEXT("CO_PrivateSource"));
			const USkeletalMeshLODSettings* LODSettings = NewObject<USkeletalMeshLODSettings>(Source);
			const FString LODSettingsText = LODSettings->GetPathName();
			const FCustomizableObjectScriptingNodeInfo SourceNode = Scripting->AddNode(Source, TEXT("UCONodeSkeletalMeshObjectMake"),
				{ { TEXT("LODSettings_V2"), LODSettingsText } }, FVector2D(-400, 0));
			TestTrue(TEXT("Allowed in its own package"), GetPropertyValue(SourceNode, TEXT("LODSettings_V2")).Contains(LODSettingsText));

			UCustomizableObject* Object = CreateObject(TEXT("CO_PrivateCopy"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Property 'LODSettings_V2' references"));
			TestTrue(TEXT("AddNode refused"), Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshObjectMake"),
				{ { TEXT("LODSettings_V2"), LODSettingsText } }, FVector2D(-400, 0)).Name.IsEmpty());
			TestEqual(TEXT("Nothing added"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);

			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshObjectMake"), {}, FVector2D(-400, 0));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Property 'LODSettings_V2' references"));
			TestTrue(TEXT("SetNodeProperties refused"), Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("LODSettings_V2"), LODSettingsText } }).Name.IsEmpty());
			TestEqual(TEXT("LODSettings_V2 unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Node.Name), TEXT("LODSettings_V2")), FString(TEXT("None")));
		});

		It(TEXT("tells which properties differ from a new node's"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Modified"));
			const FCustomizableObjectScriptingNodeInfo New = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshReshape"), {}, FVector2D(-400, 0));
			TestFalse(TEXT("Has properties"), New.Properties.IsEmpty());
			TestFalse(TEXT("A new node has no modified property"), New.Properties.ContainsByPredicate(
				[](const FCustomizableObjectScriptingPropertyInfo& Info) { return Info.bIsModified; }));

			const FCustomizableObjectScriptingNodeInfo Node = Scripting->SetNodeProperties(Object, New.Name, { { TEXT("bReshapePose"), TEXT("True") }, { TEXT("BonesToDeform"), TEXT("(head)") } });
			for (const FCustomizableObjectScriptingPropertyInfo& Info : Node.Properties)
			{
				const bool bWasSet = Info.Name == TEXT("bReshapePose") || Info.Name == TEXT("BonesToDeform");
				TestEqual(FString::Printf(TEXT("%s modified"), *Info.Name), Info.bIsModified, bWasSet);
			}
		});

		It(TEXT("flags the properties their EditCondition disables, and sets them only with the values that enable them"), [this]()
		{
			// The bone settings of a Skeletal Mesh Reshape need bReshapePose, false on a new node; bRecomputeNormals needs
			// bReshapeVertices, true on a new node
			UCustomizableObject* Object = CreateObject(TEXT("CO_EditCondition"));
			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshReshape"), {}, FVector2D(-400, 0));
			const FCustomizableObjectScriptingPropertyInfo* Bones = FindProperty(Node.Properties, TEXT("BonesToDeform"));
			const FCustomizableObjectScriptingPropertyInfo* Normals = FindProperty(Node.Properties, TEXT("bRecomputeNormals"));
			TestTrue(TEXT("BonesToDeform read-only"), Bones && Bones->bIsReadOnly);
			TestTrue(TEXT("bRecomputeNormals editable"), Normals && !Normals->bIsReadOnly);

			AddExpectedErrorPlain(TEXT("[ReadOnly:Properties] Property 'BonesToDeform' of node '"));
			TestTrue(TEXT("Refused alone"), Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("BonesToDeform"), TEXT("(head)") } }).Name.IsEmpty());
			TestEqual(TEXT("BonesToDeform unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Node.Name), TEXT("BonesToDeform")), FString(TEXT("()")));

			const FCustomizableObjectScriptingNodeInfo Enabled = Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("bReshapePose"), TEXT("True") }, { TEXT("BonesToDeform"), TEXT("(head)") } });
			const FCustomizableObjectScriptingPropertyInfo* EnabledBones = FindProperty(Enabled.Properties, TEXT("BonesToDeform"));
			TestTrue(TEXT("Set with bReshapePose, and editable"), EnabledBones && EnabledBones->Value.Contains(TEXT("head")) && !EnabledBones->bIsReadOnly);

			// Set before being disabled, as a user can do
			const FCustomizableObjectScriptingNodeInfo Disabled = Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("bRecomputeNormals"), TEXT("True") }, { TEXT("bReshapeVertices"), TEXT("False") } });
			const FCustomizableObjectScriptingPropertyInfo* DisabledNormals = FindProperty(Disabled.Properties, TEXT("bRecomputeNormals"));
			TestTrue(TEXT("Set, then disabled"), DisabledNormals && DisabledNormals->Value == TEXT("True") && DisabledNormals->bIsReadOnly);

			// AddNode too
			AddExpectedErrorPlain(TEXT("[ReadOnly:Properties] Property 'PhysicsBodiesToDeform' of a new 'UCONodeSkeletalMeshReshape' node"));
			TestTrue(TEXT("AddNode refused"), Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshReshape"), { { TEXT("PhysicsBodiesToDeform"), TEXT("(pelvis)") } }, FVector2D(-400, 300)).Name.IsEmpty());
			TestFalse(TEXT("AddNode with bReshapePhysics"), Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshReshape"),
				{ { TEXT("bReshapePhysics"), TEXT("True") }, { TEXT("PhysicsBodiesToDeform"), TEXT("(pelvis)") } }, FVector2D(-400, 300)).Name.IsEmpty());
		});

		It(TEXT("reads properties whose EditCondition tests an object, which the editor's evaluator cannot read, without an error"), [this]()
		{
			// The base Object node's RealTimeMorphSelectionOverrides has EditCondition "ParentObject==nullptr": EditConditionEvaluator
			// logged an error for it, and failed open
			UCustomizableObject* Object = CreateObject(TEXT("CO_ObjectCondition"));
			const FCustomizableObjectScriptingNodeInfo Base = Scripting->GetNodeInfo(Object, GetBaseNode(Object).Name);
			const FCustomizableObjectScriptingPropertyInfo* Overrides = FindProperty(Base.Properties, TEXT("RealTimeMorphSelectionOverrides"));
			TestTrue(TEXT("Listed and editable on a root object"), Overrides && !Overrides->bIsReadOnly);
		});

		It(TEXT("undoes one call as one step"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Undo"));
			AddFloatParameter(Object);
			TestEqual(TEXT("Node count after AddNode"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Node count after undo"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});
	});

	Describe(TEXT("NodeRebuild"), [this]()
	{
		It(TEXT("rebuilds a node's pins from a property set after adding it"), [this]()
		{
			// An Expose Pin builds its input from its PinType only when created; the context menu sets it before
			UCustomizableObject* Object = CreateObject(TEXT("CO_RebuildPins"));
			const FCustomizableObjectScriptingNodeInfo Expose = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeExposePin"), {}, FVector2D(-400, 0));
			const FCustomizableObjectScriptingNodeInfo Typed = Scripting->SetNodeProperties(Object, Expose.Name, { { TEXT("PinType"), TEXT("float") } });
			const FCustomizableObjectScriptingPinInfo* Input = Typed.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Input"); });
			TestTrue(TEXT("Float input built"), Input && Input->PinType == TEXT("float") && Typed.Pins.Num() == 1);

			// Links are kept where the pins remain
			const FCustomizableObjectScriptingNodeInfo Height = AddFloatParameter(Object);
			Scripting->AddLink(Object, Height.Name + TEXT(".Float"), Input ? Input->Path : FString());
			const FCustomizableObjectScriptingNodeInfo Renamed = Scripting->SetNodeProperties(Object, Expose.Name, { { TEXT("Name"), TEXT("Height") } });
			const FCustomizableObjectScriptingPinInfo* Kept = Renamed.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Input"); });
			TestTrue(TEXT("Link kept"), Kept && Kept->LinkedPinPaths.Contains(Height.Name + TEXT(".Float")));
		});

		It(TEXT("reads an empty array as () and sets it back, also when given as nothing"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_EmptyArray"));
			const FCustomizableObjectScriptingNodeInfo Mesh = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMesh"), {}, FVector2D(-400, 0));
			TestEqual(TEXT("Empty array value"), GetPropertyValue(Mesh, TEXT("UsedRealTimeMorphTargetNames")), FString(TEXT("()")));
			Scripting->SetNodeProperties(Object, Mesh.Name, { { TEXT("UsedRealTimeMorphTargetNames"), TEXT("()") } });
			Scripting->SetNodeProperties(Object, Mesh.Name, { { TEXT("UsedRealTimeMorphTargetNames"), FString() } });
			TestEqual(TEXT("Still empty"), GetPropertyValue(Scripting->GetNodeInfo(Object, Mesh.Name), TEXT("UsedRealTimeMorphTargetNames")), FString(TEXT("()")));
		});

		It(TEXT("keeps a projector's DefaultValue set together with its ProjectorBone, which resets it"), [this]()
		{
			// Copying a projector sets all its properties at once: ProjectorBone, declared after DefaultValue, reset the
			// position, direction and up of DefaultValue to zero, which made the compiler drop the projection
			UCustomizableObject* Object = CreateObject(TEXT("CO_ProjectorBone"));
			const FCustomizableObjectScriptingNodeInfo Projector = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeProjectorParameter"),
				{ { TEXT("ParameterName"), TEXT("Tattoo Position") } }, FVector2D(-400, 0));
			const FString Placed = TEXT("(Position=(X=39.5,Y=-1.25,Z=121.5),Direction=(X=0,Y=-1,Z=0),Up=(X=0,Y=0,Z=1),Scale=(X=6,Y=6,Z=26),Angle=2)");
			for (const TCHAR* Bone : { TEXT("None"), TEXT("lowerarm_l") })
			{
				const FCustomizableObjectScriptingNodeInfo Set = Scripting->SetNodeProperties(Object, Projector.Name,
					{ { TEXT("DefaultValue"), Placed }, { TEXT("ProjectorBone"), Bone } });
				const FString Value = GetPropertyValue(Set, TEXT("DefaultValue"));
				TestTrue(FString::Printf(TEXT("Position kept with bone %s: %s"), Bone, *Value),
					Value.Contains(TEXT("Position=(X=39.500000,Y=-1.250000,Z=121.500000)")) && Value.Contains(TEXT("Up=(X=0.000000,Y=0.000000,Z=1.000000)")));
				TestEqual(TEXT("ProjectorBone"), GetPropertyValue(Set, TEXT("ProjectorBone")), FString(Bone));
			}
		});

		It(TEXT("reads and sets every element of a static array property, e.g. the UV packaging settings of each layout"), [this]()
		{
			// UVPackagingSettings[4] has one element per UV layout. Only the first was read and set, so copies kept the default
			// packaging of layouts 1 to 3, which sets the size of their layout blocks in pixels
			UCustomizableObject* Object = CreateObject(TEXT("CO_StaticArray"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial") } }, FVector2D(-500, 0));
			const FCustomizableObjectScriptingPropertyInfo* Settings = Section.Properties.FindByPredicate(
				[](const FCustomizableObjectScriptingPropertyInfo& Info) { return Info.Name == TEXT("UVPackagingSettings"); });
			if (!TestNotNull(TEXT("UVPackagingSettings"), Settings))
			{
				return;
			}

			TestEqual(TEXT("Static array type"), Settings->Type, FString(TEXT("FLayoutSettings[4]")));

			// Elements left out keep their value: the first is given as it is, the second changes, the others are left out
			const FCustomizableObjectScriptingNodeInfo Set = Scripting->SetNodeProperties(Object, Section.Name,
				{ { TEXT("UVPackagingSettings"), TEXT("((MaxGridSizeX=Value_4,MaxGridSizeY=Value_4),(MaxGridSizeX=Value_16,MaxGridSizeY=Value_8))") } });
			const FString Value = GetPropertyValue(Set, TEXT("UVPackagingSettings"));
			TestTrue(FString::Printf(TEXT("Second element set: %s"), *Value), Value.Contains(TEXT("MaxGridSizeX=Value_16,MaxGridSizeY=Value_8")));

			// What GetNodeInfo returns can be set back unchanged
			const FCustomizableObjectScriptingNodeInfo SetBack = Scripting->SetNodeProperties(Object, Section.Name, { { TEXT("UVPackagingSettings"), Value } });
			TestEqual(TEXT("Round trip"), GetPropertyValue(SetBack, TEXT("UVPackagingSettings")), Value);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties]"));
			Scripting->SetNodeProperties(Object, Section.Name, { { TEXT("UVPackagingSettings"), TEXT("((),(),(),(),())") } });
		});
	});

	Describe(TEXT("ExternalPins"), [this]()
	{
		It(TEXT("takes the value of an Expose Pin of another object, and reports its source"), [this]()
		{
			UCustomizableObject* Source = CreateObject(TEXT("CO_ExposeSource"));
			const FCustomizableObjectScriptingNodeInfo Expose = Scripting->AddNode(Source, TEXT("UCustomizableObjectNodeExposePin"),
				{ { TEXT("PinType"), TEXT("float") }, { TEXT("Name"), TEXT("Height") } }, FVector2D(-400, 0));
			UCustomizableObject* User = CreateObject(TEXT("CO_ExternalUser"));
			const FCustomizableObjectScriptingNodeInfo External = Scripting->AddNode(User, TEXT("UCustomizableObjectNodeExternalPin"), { { TEXT("PinType"), TEXT("float") } }, FVector2D(-400, 0));

			const FCustomizableObjectScriptingNodeInfo Linked = Scripting->SetExternalPinSource(User, External.Name, Source, Expose.Name);
			TestEqual(TEXT("Source object"), Linked.ExternalPinSourceObject, Source->GetPathName());
			TestEqual(TEXT("Source Expose Pin"), Linked.ExternalPinSourceNode, Expose.Name);
			TestTrue(TEXT("Float output"), Linked.Pins.ContainsByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output") && Pin.PinType == TEXT("float"); }));
			TestEqual(TEXT("Reported by GetNodeInfo"), Scripting->GetNodeInfo(User, External.Name).ExternalPinSourceNode, Expose.Name);

			// Only the object, as choosing it in the details panel does
			const FCustomizableObjectScriptingNodeInfo ObjectOnly = Scripting->SetExternalPinSource(User, External.Name, Source, FString());
			TestEqual(TEXT("Object kept"), ObjectOnly.ExternalPinSourceObject, Source->GetPathName());
			TestTrue(TEXT("No Expose Pin"), ObjectOnly.ExternalPinSourceNode.IsEmpty());
		});

		It(TEXT("takes the value of an Expose Pin of the same object"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ExposeSameObject"));
			const FCustomizableObjectScriptingNodeInfo Expose = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeExposePin"),
				{ { TEXT("PinType"), TEXT("float") }, { TEXT("Name"), TEXT("Weight") } }, FVector2D(-400, 0));
			const FCustomizableObjectScriptingNodeInfo External = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeExternalPin"), { { TEXT("PinType"), TEXT("float") } }, FVector2D(-400, 300));
			TestEqual(TEXT("Source Expose Pin"), Scripting->SetExternalPinSource(Object, External.Name, Object, Expose.Name).ExternalPinSourceNode, Expose.Name);
		});

		It(TEXT("raises on a node that is not an External Pin, an unknown Expose Pin and an Expose Pin of another type"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ExternalPinErrors"));
			const FCustomizableObjectScriptingNodeInfo MeshExpose = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeExposePin"),
				{ { TEXT("PinType"), TEXT("mesh") }, { TEXT("Name"), TEXT("Body") } }, FVector2D(-400, 0));
			const FCustomizableObjectScriptingNodeInfo External = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeExternalPin"), { { TEXT("PinType"), TEXT("float") } }, FVector2D(-400, 300));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeName]"));
			Scripting->SetExternalPinSource(Object, MeshExpose.Name, Object, MeshExpose.Name);
			AddExpectedErrorPlain(TEXT("[NotFound:ExposePinNodeName]"));
			Scripting->SetExternalPinSource(Object, External.Name, Object, TEXT("NoSuchNode"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:ExposePinNodeName]"));
			Scripting->SetExternalPinSource(Object, External.Name, Object, MeshExpose.Name);
			TestTrue(TEXT("No source set"), Scripting->GetNodeInfo(Object, External.Name).ExternalPinSourceNode.IsEmpty());
		});
	});

	Describe(TEXT("Comments"), [this]()
	{
		It(TEXT("adds a comment box with its title, size and color, retitles, moves and removes it"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentBox"));
			const FLinearColor Green(0.2f, 0.8f, 0.2f, 1.0f);
			const FCustomizableObjectScriptingNodeInfo Box = Scripting->AddComment(Object, TEXT("Skin"), FVector2D(-950, -50), FVector2D(600, 300), Green);
			TestTrue(TEXT("Is a comment box"), Box.bIsComment);
			TestEqual(TEXT("Title"), Box.Comment, FString(TEXT("Skin")));
			TestEqual(TEXT("Position"), Box.Position, FVector2D(-950, -50));
			TestEqual(TEXT("Size"), Box.CommentSize, FVector2D(600, 300));
			TestEqual(TEXT("Color"), Box.CommentColor, Green);
			TestTrue(TEXT("No pins"), Box.Pins.IsEmpty());

			Scripting->SetNodeComment(Object, Box.Name, TEXT("Skin color"));
			Scripting->SetNodePosition(Object, Box.Name, FVector2D(-1000, -100));
			const FCustomizableObjectScriptingNodeInfo Edited = Scripting->GetNodeInfo(Object, Box.Name);
			TestEqual(TEXT("New title"), Edited.Comment, FString(TEXT("Skin color")));
			TestEqual(TEXT("New position"), Edited.Position, FVector2D(-1000, -100));

			Scripting->RemoveNodes(Object, { Box.Name });
			TestFalse(TEXT("Removed"), Scripting->GetGraphInfo(Object).Nodes.ContainsByPredicate(
				[&Box](const FCustomizableObjectScriptingNodeInfo& Node) { return Node.Name == Box.Name; }));
		});

		It(TEXT("reads and sets a comment box's size, color, font size, bubble, move mode and details"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentBoxSettings"));
			const FCustomizableObjectScriptingNodeInfo Box = Scripting->AddComment(Object, TEXT("Body"), FVector2D(0, 0), FVector2D(400, 100), FLinearColor::White);
			for (const TCHAR* Name : { TEXT("NodeWidth"), TEXT("NodeHeight"), TEXT("CommentColor"), TEXT("FontSize"),
				TEXT("bCommentBubbleVisible_InDetailsPanel"), TEXT("bColorCommentBubble"), TEXT("MoveMode"), TEXT("NodeDetails") })
			{
				TestTrue(FString::Printf(TEXT("Property %s listed"), Name), Box.Properties.ContainsByPredicate(
					[Name](const FCustomizableObjectScriptingPropertyInfo& Property) { return Property.Name == Name; }));
			}

			const FCustomizableObjectScriptingNodeInfo Set = Scripting->SetNodeProperties(Object, Box.Name, {
				{ TEXT("NodeWidth"), TEXT("800") }, { TEXT("NodeHeight"), TEXT("450") }, { TEXT("CommentColor"), TEXT("(R=1,G=0,B=0,A=1)") },
				{ TEXT("FontSize"), TEXT("24") }, { TEXT("bCommentBubbleVisible_InDetailsPanel"), TEXT("True") }, { TEXT("bColorCommentBubble"), TEXT("True") },
				{ TEXT("MoveMode"), TEXT("NoGroupMovement") }, { TEXT("NodeDetails"), TEXT("Body meshes and materials") } });
			TestEqual(TEXT("Size"), Set.CommentSize, FVector2D(800, 450));
			TestEqual(TEXT("Color"), Set.CommentColor, FLinearColor(1, 0, 0, 1));
			TestEqual(TEXT("FontSize"), GetPropertyValue(Set, TEXT("FontSize")), FString(TEXT("24")));
			TestEqual(TEXT("Show Bubble When Zoomed"), GetPropertyValue(Set, TEXT("bCommentBubbleVisible_InDetailsPanel")), FString(TEXT("True")));
			TestEqual(TEXT("Color Bubble"), GetPropertyValue(Set, TEXT("bColorCommentBubble")), FString(TEXT("True")));
			TestTrue(TEXT("MoveMode"), GetPropertyValue(Set, TEXT("MoveMode")).EndsWith(TEXT("NoGroupMovement")));
			TestTrue(TEXT("Details"), GetPropertyValue(Set, TEXT("NodeDetails")).Contains(TEXT("Body meshes and materials")));
			TestEqual(TEXT("Title kept"), Set.Comment, FString(TEXT("Body")));
		});

		It(TEXT("rejects a comment box size or font size its details panel does not allow, and sets nothing"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentBoxLimits"));
			const FCustomizableObjectScriptingNodeInfo Box = Scripting->AddComment(Object, TEXT("Limits"), FVector2D(0, 0), FVector2D(400, 100), FLinearColor::White);
			const FString FontSize = GetPropertyValue(Box, TEXT("FontSize"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] NodeWidth must be at least 1"));
			Scripting->SetNodeProperties(Object, Box.Name, { { TEXT("FontSize"), TEXT("30") }, { TEXT("NodeWidth"), TEXT("0") } });
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] FontSize must be between 1 and 1000"));
			Scripting->SetNodeProperties(Object, Box.Name, { { TEXT("FontSize"), TEXT("1001") } });

			const FCustomizableObjectScriptingNodeInfo Unchanged = Scripting->GetNodeInfo(Object, Box.Name);
			TestEqual(TEXT("Size unchanged"), Unchanged.CommentSize, FVector2D(400, 100));
			TestEqual(TEXT("FontSize unchanged"), GetPropertyValue(Unchanged, TEXT("FontSize")), FontSize);
		});

		It(TEXT("sets and clears the comment bubble of a node"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_NodeComment"));
			const FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);
			Scripting->SetNodeComment(Object, Node.Name, TEXT("Character height, in meters"));
			TestEqual(TEXT("Comment"), Scripting->GetNodeInfo(Object, Node.Name).Comment, FString(TEXT("Character height, in meters")));
			const FCustomizableObjectScriptingGraphInfo Graph = Scripting->GetGraphInfo(Object);
			const FCustomizableObjectScriptingNodeInfo* InGraph = Graph.Nodes.FindByPredicate(
				[&Node](const FCustomizableObjectScriptingNodeInfo& Info) { return Info.Name == Node.Name; });
			TestTrue(TEXT("Comment in the graph info, not a comment box"), InGraph && InGraph->Comment == TEXT("Character height, in meters") && !InGraph->bIsComment);

			Scripting->SetNodeComment(Object, Node.Name, FString());
			TestTrue(TEXT("Cleared"), Scripting->GetNodeInfo(Object, Node.Name).Comment.IsEmpty());
		});

		It(TEXT("undoes adding a comment box as one step"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentUndo"));
			Scripting->AddComment(Object, TEXT("Group"), FVector2D(0, 0), FVector2D(400, 100), FLinearColor::White);
			TestEqual(TEXT("Node count after AddComment"), Scripting->GetGraphInfo(Object).Nodes.Num(), 2);
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Node count after undo"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});

		It(TEXT("raises on a size under 1 and on an unknown node"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentErrors"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Size]"));
			Scripting->AddComment(Object, TEXT("Empty"), FVector2D(0, 0), FVector2D(0, 100), FLinearColor::White);
			AddExpectedErrorPlain(TEXT("[NotFound:NodeName]"));
			Scripting->SetNodeComment(Object, TEXT("NoSuchNode"), TEXT("Text"));
			TestEqual(TEXT("Nothing added"), Scripting->GetGraphInfo(Object).Nodes.Num(), 1);
		});
	});

	Describe(TEXT("Pins"), [this]()
	{
		It(TEXT("adds and removes LOD inputs of a Skeletal Mesh Make node, as its Add pin button and Remove pin entry do"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_AddLodPin"));
			const FCustomizableObjectScriptingNodeInfo Make = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshMake_V2"), {}, FVector2D(-400, 0));
			TestTrue(TEXT("Has an Add pin button"), Make.bCanAddPin);
			const FCustomizableObjectScriptingPinInfo* Lod0 = FindPin(Make, TEXT("LOD 0"), TEXT("Input"));
			const FCustomizableObjectScriptingPinDetails* Lod0Details = FindPinDetails(Make, Lod0);
			TestTrue(TEXT("The only LOD cannot be removed"), Lod0Details && !Lod0Details->bCanRemove);

			const TArray<FCustomizableObjectScriptingPinInfo> Added = Scripting->AddPin(Object, Make.Name);
			if (!TestEqual(TEXT("One pin added"), Added.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("Added pin"), Added[0].Path, Make.Name + TEXT(".LOD 1"));
			TestEqual(TEXT("Added pin direction"), Added[0].Direction, FString(TEXT("Input")));
			const FCustomizableObjectScriptingNodeInfo WithLod1 = Scripting->GetNodeInfo(Object, Make.Name);
			const FCustomizableObjectScriptingPinDetails* AddedDetails = FindPinDetails(WithLod1, &Added[0]);
			TestTrue(TEXT("Added pin can be removed"), AddedDetails && AddedDetails->bCanRemove);

			// The node refuses to remove a linked LOD pin
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"), {}, FVector2D(-800, 0));
			const FString SectionOutput = Section.Name + TEXT(".Mesh Section_Output_Pin");
			Scripting->AddLink(Object, SectionOutput, Added[0].Path);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
			Scripting->RemovePin(Object, Added[0].Path);
			TestNotNull(TEXT("Linked LOD pin kept"), FindPin(Scripting->GetNodeInfo(Object, Make.Name), TEXT("LOD 1"), TEXT("Input")));

			Scripting->RemoveLink(Object, SectionOutput, Added[0].Path);
			Scripting->RemovePin(Object, Added[0].Path);
			const FCustomizableObjectScriptingNodeInfo Removed = Scripting->GetNodeInfo(Object, Make.Name);
			TestNull(TEXT("LOD 1 removed"), FindPin(Removed, TEXT("LOD 1"), TEXT("Input")));
			TestNotNull(TEXT("LOD 0 kept"), FindPin(Removed, TEXT("LOD 0"), TEXT("Input")));
		});

		It(TEXT("adds morph inputs to a Mesh Morph Stack Definition, names them, and removes them"), [this]()
		{
			// Each input is named "Target"; the morph it applies is the name typed in its name box
			UCustomizableObject* Object = CreateObject(TEXT("CO_MorphStackPins"));
			const FCustomizableObjectScriptingNodeInfo Stack = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeMeshMorphStackDefinition"), {}, FVector2D(-400, 0));
			Scripting->AddPin(Object, Stack.Name);
			Scripting->AddPin(Object, Stack.Name);
			const FString FirstTarget = Stack.Name + TEXT(".Target#0");
			const FString SecondTarget = Stack.Name + TEXT(".Target#1");

			Scripting->SetPinName(Object, SecondTarget, TEXT("Ear Size"));
			const FCustomizableObjectScriptingNodeInfo Named = Scripting->GetNodeInfo(Object, Stack.Name);
			auto FindByPath = [](const FCustomizableObjectScriptingNodeInfo& Node, const FString& Path)
			{
				return Node.Pins.FindByPredicate([&Path](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == Path; });
			};

			const FCustomizableObjectScriptingPinInfo* First = FindByPath(Named, FirstTarget);
			const FCustomizableObjectScriptingPinInfo* Second = FindByPath(Named, SecondTarget);
			const FCustomizableObjectScriptingPinDetails* FirstDetails = FindPinDetails(Named, First);
			const FCustomizableObjectScriptingPinDetails* SecondDetails = FindPinDetails(Named, Second);
			TestTrue(TEXT("Second target named"), SecondDetails && SecondDetails->bCanRename && SecondDetails->EditableName == TEXT("Ear Size"));
			TestTrue(TEXT("First target not named"), FirstDetails && FirstDetails->bCanRename && FirstDetails->EditableName != TEXT("Ear Size"));

			const FCustomizableObjectScriptingNodeInfo Factor = AddFloatParameter(Object);
			const FString FactorOutput = Factor.Name + TEXT(".Float");
			Scripting->AddLink(Object, FactorOutput, SecondTarget);

			// Removing the first leaves one "Target", no longer numbered, with its name and link
			Scripting->RemovePin(Object, FirstTarget);
			const FCustomizableObjectScriptingNodeInfo OneLeft = Scripting->GetNodeInfo(Object, Stack.Name);
			const FCustomizableObjectScriptingPinInfo* Remaining = FindByPath(OneLeft, Stack.Name + TEXT(".Target"));
			const FCustomizableObjectScriptingPinDetails* RemainingDetails = FindPinDetails(OneLeft, Remaining);
			const bool bKeepsNameAndLink = RemainingDetails && RemainingDetails->EditableName == TEXT("Ear Size")
				&& Remaining->LinkedPinPaths.Contains(FactorOutput);
			TestTrue(TEXT("Remaining target keeps its name and link"), bKeepsNameAndLink);

			// This node removes a linked input: its link goes with it
			Scripting->RemovePin(Object, Stack.Name + TEXT(".Target"));
			TestNull(TEXT("No target left"), FindPin(Scripting->GetNodeInfo(Object, Stack.Name), TEXT("Target"), TEXT("Input")));
			const FCustomizableObjectScriptingNodeInfo FactorInfo = Scripting->GetNodeInfo(Object, Factor.Name); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* FactorPin = FindPin(FactorInfo, TEXT("Float"), TEXT("Output"));
			TestTrue(TEXT("Link removed with the pin"), FactorPin && FactorPin->LinkedPinPaths.IsEmpty());
		});

		It(TEXT("raises when a node refuses a pin name, e.g. a material slot index that is not a number, and keeps the old one"), [this]()
		{
			// A Skeletal Mesh Modify's "Add Material Slot" button adds a material pin and a slot pin, whose name box takes the
			// slot's name, or its index once the slot pin's Search By setting is Index
			UCustomizableObject* Object = CreateObject(TEXT("CO_SlotIndex"));
			const FCustomizableObjectScriptingNodeInfo Modify = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshModify"), {}, FVector2D(-400, 0));
			Scripting->AddPin(Object, Modify.Name);
			const FCustomizableObjectScriptingNodeInfo WithSlot = Scripting->GetNodeInfo(Object, Modify.Name);
			const FCustomizableObjectScriptingPinInfo* SlotPin = FindPinByDetails(WithSlot,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details) { return Details.bCanRename; });
			const FCustomizableObjectScriptingPinDetails* SlotDetails = FindPinDetails(WithSlot, SlotPin);
			if (!TestNotNull(TEXT("Slot pin"), SlotDetails))
			{
				return;
			}

			const FString SlotPath = SlotPin->Path;
			const FCustomizableObjectScriptingPropertyInfo* SearchBy = FindProperty(SlotDetails->Properties, TEXT("SearchMaterialSlotBy"));
			TestTrue(TEXT("Search By not modified on a new slot"), SearchBy && !SearchBy->bIsModified);

			const FCustomizableObjectScriptingNodeInfo ByIndex = Scripting->SetPinProperties(Object, SlotPath, { { TEXT("SearchMaterialSlotBy"), TEXT("Index") } });
			const FCustomizableObjectScriptingPinInfo* IndexPin = ByIndex.Pins.FindByPredicate([&SlotPath](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == SlotPath; });
			const FCustomizableObjectScriptingPinDetails* IndexDetails = FindPinDetails(ByIndex, IndexPin);
			const FCustomizableObjectScriptingPropertyInfo* IndexSearchBy = nullptr;
			if (IndexDetails)
			{
				IndexSearchBy = FindProperty(IndexDetails->Properties, TEXT("SearchMaterialSlotBy"));
			}

			TestTrue(TEXT("Search By modified"), IndexSearchBy && IndexSearchBy->bIsModified);
			Scripting->SetPinName(Object, SlotPath, TEXT("2"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Name] Node '"));
			Scripting->SetPinName(Object, SlotPath, TEXT("Body"));

			const FCustomizableObjectScriptingNodeInfo Node = Scripting->GetNodeInfo(Object, Modify.Name);
			const FCustomizableObjectScriptingPinInfo* Kept = Node.Pins.FindByPredicate([&SlotPath](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == SlotPath; });
			const FCustomizableObjectScriptingPinDetails* KeptDetails = FindPinDetails(Node, Kept);
			TestTrue(TEXT("Index kept"), KeptDetails && KeptDetails->EditableName == TEXT("2"));
		});

		It(TEXT("raises when a function that edits a Customizable Object node is given a comment box"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_CommentNotANode"));
			const FCustomizableObjectScriptingNodeInfo Box = Scripting->AddComment(Object, TEXT("Notes"), FVector2D::ZeroVector, FVector2D(400, 100), FLinearColor::White);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeName] Node '"));
			TestTrue(TEXT("No pin added"), Scripting->AddPin(Object, Box.Name).IsEmpty());
		});

		It(TEXT("names a parameter through the name box of its Name pin"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ParameterNamePin"));
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			const FCustomizableObjectScriptingPinInfo* NamePin = FindPin(Parameter, TEXT("Name"), TEXT("Input"));
			const FCustomizableObjectScriptingPinDetails* NamePinDetails = FindPinDetails(Parameter, NamePin);
			TestTrue(TEXT("Name pin can be named, showing the parameter name"), NamePinDetails && NamePinDetails->bCanRename && NamePinDetails->EditableName == TEXT("Height"));

			Scripting->SetPinName(Object, Parameter.Name + TEXT(".Name"), TEXT("Body Height"));
			TestEqual(TEXT("ParameterName"), GetPropertyValue(Scripting->GetNodeInfo(Object, Parameter.Name), TEXT("ParameterName")), FString(TEXT("Body Height")));
		});

		It(TEXT("undoes adding a pin as one step"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_AddPinUndo"));
			const FCustomizableObjectScriptingNodeInfo Make = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshMake_V2"), {}, FVector2D(-400, 0));
			Scripting->AddPin(Object, Make.Name);
			TestNotNull(TEXT("LOD 1 added"), FindPin(Scripting->GetNodeInfo(Object, Make.Name), TEXT("LOD 1"), TEXT("Input")));
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestNull(TEXT("LOD 1 gone after undo"), FindPin(Scripting->GetNodeInfo(Object, Make.Name), TEXT("LOD 1"), TEXT("Input")));
		});

		It(TEXT("raises on a node without an Add pin button, a pin it cannot remove and a pin without a name box"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinErrors"));
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			const FCustomizableObjectScriptingNodeInfo Make = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshMake_V2"), {}, FVector2D(-400, 200));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeName]"));
			Scripting->AddPin(Object, Parameter.Name);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
			Scripting->RemovePin(Object, Make.Name + TEXT(".LOD 0"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
			Scripting->SetPinName(Object, Make.Name + TEXT(".Skeletal Mesh"), TEXT("Body"));
			AddExpectedErrorPlain(TEXT("[NotFound:PinPath]"));
			Scripting->RemovePin(Object, Make.Name + TEXT(".NoSuchPin"));

			TestNotNull(TEXT("LOD 0 kept"), FindPin(Scripting->GetNodeInfo(Object, Make.Name), TEXT("LOD 0"), TEXT("Input")));
		});

		It(TEXT("picks the pin of the given direction when an input and an output share a name"), [this]()
		{
			// A Texture Invert node has an input and an output both named "Texture", so both have the path "Node.Texture"
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinDirection"));
			const FCustomizableObjectScriptingNodeInfo Invert = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTextureInvert"), {}, FVector2D(-400, 0));
			const FString TexturePath = Invert.Name + TEXT(".Texture");
			TestTrue(TEXT("Input and output named Texture"), FindPin(Invert, TEXT("Texture"), TEXT("Input")) && FindPin(Invert, TEXT("Texture"), TEXT("Output")));

			AddExpectedErrorPlain(TEXT("Output pin '") + TexturePath + TEXT("' cannot be removed"));
			Scripting->RemovePin(Object, TexturePath, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("Input pin '") + TexturePath + TEXT("' cannot be removed"));
			Scripting->RemovePin(Object, TexturePath, TEXT("Input"));
			// Without a direction the name is ambiguous, as the caller may not know of the other pin
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Node '") + Invert.Name + TEXT("' has an input and an output pin named 'Texture'"));
			Scripting->SetPinName(Object, TexturePath, TEXT("Inverted"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Node '") + Invert.Name + TEXT("' has an input and an output pin named 'Texture'"));
			Scripting->RemovePin(Object, TexturePath);
			AddExpectedErrorPlain(TEXT("Output pin '") + TexturePath + TEXT("' has no name box"));
			Scripting->SetPinName(Object, TexturePath, TEXT("Inverted"), TEXT("output"));

			// A direction without a pin of that name, and a direction that is not one
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			AddExpectedErrorPlain(TEXT("[NotFound:PinPath]"));
			Scripting->SetPinName(Object, Parameter.Name + TEXT(".Name"), TEXT("Body Height"), TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Direction]"));
			Scripting->SetPinName(Object, Parameter.Name + TEXT(".Name"), TEXT("Body Height"), TEXT("Sideways"));
			TestEqual(TEXT("ParameterName unchanged"), GetPropertyValue(Scripting->GetNodeInfo(Object, Parameter.Name), TEXT("ParameterName")), FString(TEXT("Height")));

			Scripting->SetPinName(Object, Parameter.Name + TEXT(".Name"), TEXT("Body Height"), TEXT("Input"));
			TestEqual(TEXT("ParameterName"), GetPropertyValue(Scripting->GetNodeInfo(Object, Parameter.Name), TEXT("ParameterName")), FString(TEXT("Body Height")));
		});

		It(TEXT("sets a Mesh Section texture pin to Mutable through its PinMode, as its Pin Viewer does"), [this]()
		{
			// Images that projections or modifiers add to a texture only reach it if its pin is in Mutable mode. A section whose
			// node default is passthrough can set single pins to Mutable: a recreated graph lost them, and its projections with them.
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinMode"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/EngineMaterials/EmissiveTexturedMaterial.EmissiveTexturedMaterial") }, { TEXT("TextureParametersMode"), TEXT("Passthrough") } },
				FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* Image = Section.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Input") && Pin.PinType == TEXT("passThroughParameterImage"); });
			if (!TestNotNull(TEXT("Passthrough image input of the section"), Image))
			{
				return;
			}

			auto GetSetting = [this](const FCustomizableObjectScriptingNodeInfo& Node, const FCustomizableObjectScriptingPinInfo* Pin, const FString& Name)
			{
				const FCustomizableObjectScriptingPinDetails* Details = FindPinDetails(Node, Pin);
				const FCustomizableObjectScriptingPropertyInfo* Setting = nullptr;
				if (Details)
				{
					Setting = Details->Properties.FindByPredicate([&Name](const FCustomizableObjectScriptingPropertyInfo& Info) { return Info.Name == Name; });
				}

				return Setting ? Setting->Value : FString();
			};

			const FString DefaultMode = GetSetting(Section, Image, TEXT("PinMode"));
			TestEqual(TEXT("PinMode follows the node"), DefaultMode, FString(TEXT("Default")));
			const FString ImagePath = Image->Path;
			const FString ImageName = Image->Name;

			const FCustomizableObjectScriptingNodeInfo Set = Scripting->SetPinProperties(Object, ImagePath, { { TEXT("PinMode"), TEXT("Mutable") } });
			const FCustomizableObjectScriptingPinInfo* Mutable = FindPin(Set, ImageName, TEXT("Input"));
			const FString MutableMode = GetSetting(Set, Mutable, TEXT("PinMode"));
			TestTrue(TEXT("Pin in Mutable mode"), Mutable && Mutable->PinType == TEXT("image") && MutableMode == TEXT("Mutable"));

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			const FCustomizableObjectScriptingNodeInfo Undone = Scripting->GetNodeInfo(Object, Section.Name);
			const FCustomizableObjectScriptingPinInfo* UndonePin = FindPin(Undone, ImageName, TEXT("Input"));
			const FString UndoneMode = GetSetting(Undone, UndonePin, TEXT("PinMode"));
			TestEqual(TEXT("PinMode undone"), UndoneMode, FString(TEXT("Default")));
			TestEqual(TEXT("Pin type undone"), UndonePin ? UndonePin->PinType : FString(), FString(TEXT("passThroughParameterImage")));

			AddExpectedErrorPlain(TEXT("[NotFound:Properties] Pin '") + ImagePath + TEXT("' has no settable property 'NoSuchSetting'"));
			Scripting->SetPinProperties(Object, ImagePath, { { TEXT("NoSuchSetting"), TEXT("1") } });
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties]"));
			Scripting->SetPinProperties(Object, ImagePath, { { TEXT("PinMode"), TEXT("Sideways") } });
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Output pin '") + Parameter.Name + TEXT(".Float' has no settings"));
			Scripting->SetPinProperties(Object, Parameter.Name + TEXT(".Float"), { { TEXT("PinMode"), TEXT("Mutable") } });

		});

		It(TEXT("refuses to change the PinMode of a linked pin, as the Pin Viewer does"), [this]()
		{
			// Linking a texture to a passthrough texture pin sets its mode to Mutable, which then cannot change while linked
			UCustomizableObject* Object = CreateObject(TEXT("CO_LinkedPinMode"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/EngineMaterials/EmissiveTexturedMaterial.EmissiveTexturedMaterial") }, { TEXT("TextureParametersMode"), TEXT("Passthrough") } },
				FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* Image = Section.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Input") && Pin.PinType == TEXT("passThroughParameterImage"); });
			const FCustomizableObjectScriptingNodeInfo Texture = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTexture"),
				{ { TEXT("Texture"), TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture") } }, FVector2D(-900, 0));
			const FCustomizableObjectScriptingPinInfo* TextureOutput = Texture.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output"); });
			if (!TestNotNull(TEXT("Passthrough image input of the section"), Image) || !TestNotNull(TEXT("Texture output"), TextureOutput))
			{
				return;
			}

			const FString ImagePath = Image->Path;
			const FString ImageName = Image->Name;
			Scripting->AddLink(Object, TextureOutput->Path, ImagePath);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Setting 'PinMode' of pin '") + ImagePath + TEXT("' cannot be changed now"));
			Scripting->SetPinProperties(Object, ImagePath, { { TEXT("PinMode"), TEXT("Passthrough") } });
			const FCustomizableObjectScriptingNodeInfo Refused = Scripting->GetNodeInfo(Object, Section.Name); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Kept = FindPin(Refused, ImageName, TEXT("Input"));
			TestEqual(TEXT("Linked pin keeps its mode"), Kept ? Kept->PinType : FString(), FString(TEXT("image")));
		});

		It(TEXT("hides and shows a pin, as the visibility box of the Pin Viewer does"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinHidden"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial") } }, FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* Color = FindPinByDetails(Section,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details)
				{
					return Pin.Direction == TEXT("Input") && Pin.PinType == TEXT("color") && Details.bIsHidden;
				});
			if (!TestNotNull(TEXT("Hidden color input of the section"), Color))
			{
				return;
			}

			const FString ColorPath = Color->Path;
			const FString ColorName = Color->Name;
			Scripting->SetPinHidden(Object, ColorPath, false);
			auto IsHidden = [this, Object, &Section, &ColorName]()
			{
				const FCustomizableObjectScriptingNodeInfo Info = Scripting->GetNodeInfo(Object, Section.Name); // FindPin points into it
				const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Info, ColorName, TEXT("Input"));
				const FCustomizableObjectScriptingPinDetails* Details = FindPinDetails(Info, Pin);
				return !Details || Details->bIsHidden;
			};

			TestFalse(TEXT("Shown"), IsHidden());
			Scripting->SetPinHidden(Object, ColorPath, true);
			TestTrue(TEXT("Hidden again"), IsHidden());

			// A linked pin, and a pin of a node without a Pin Viewer, cannot be hidden
			const FCustomizableObjectScriptingNodeInfo Constant = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D(-900, 0));
			Scripting->AddLink(Object, Constant.Name + TEXT(".Color"), ColorPath);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Input pin '") + ColorPath + TEXT("' cannot be hidden"));
			Scripting->SetPinHidden(Object, ColorPath, true);
			TestFalse(TEXT("Linked pin stays shown"), IsHidden());
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Output pin '") + Constant.Name + TEXT(".Color' cannot be hidden"));
			Scripting->SetPinHidden(Object, Constant.Name + TEXT(".Color"), true);
		});

		It(TEXT("changes the type of a Material Modify parameter pin, as the Pin Type entry of its context menu does"), [this]()
		{
			// The node's "Add Parameter pin" button adds a Float parameter pin, which the context menu can change to a Color, a
			// Texture or a Passthrough Texture
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinType"));
			const FCustomizableObjectScriptingNodeInfo Modify = Scripting->AddNode(Object, TEXT("UCONodeMaterialModify"), {}, FVector2D(-400, 0));
			Scripting->AddPin(Object, Modify.Name);
			const FCustomizableObjectScriptingNodeInfo WithParameter = Scripting->GetNodeInfo(Object, Modify.Name);
			const FCustomizableObjectScriptingPinInfo* Parameter = FindPinByDetails(WithParameter,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details) { return !Details.AllowedPinTypes.IsEmpty(); });
			const FCustomizableObjectScriptingPinDetails* ParameterDetails = FindPinDetails(WithParameter, Parameter);
			if (!TestNotNull(TEXT("Parameter pin with allowed types"), ParameterDetails))
			{
				return;
			}

			TestEqual(TEXT("New parameter pin type"), Parameter->PinType, FString(TEXT("float")));
			const TConstArrayView<FName> AllowedTypes = ParameterDetails->AllowedPinTypes;
			const bool bHasAllowedTypes = AllowedTypes.Contains(FName(TEXT("float"))) && AllowedTypes.Contains(FName(TEXT("color")))
				&& AllowedTypes.Contains(FName(TEXT("image"))) && AllowedTypes.Contains(FName(TEXT("passThroughParameterImage")));
			TestTrue(TEXT("Allowed types"), bHasAllowedTypes);
			TestTrue(TEXT("No allowed subtypes"), ParameterDetails->AllowedPinSubTypes.IsEmpty());
			const FCustomizableObjectScriptingPinInfo* MaterialInput = FindPin(WithParameter, TEXT("Material"), TEXT("Input"));
			const FCustomizableObjectScriptingPinDetails* MaterialInputDetails = FindPinDetails(WithParameter, MaterialInput);
			TestTrue(TEXT("The material pin cannot change its type"), MaterialInputDetails && MaterialInputDetails->AllowedPinTypes.IsEmpty());

			const FString ParameterPath = Parameter->Path;
			const FString ParameterName = Parameter->Name;
			auto GetParameter = [this, Object, &Modify, &ParameterName]()
			{
				const FCustomizableObjectScriptingNodeInfo Info = Scripting->GetNodeInfo(Object, Modify.Name);
				const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Info, ParameterName, TEXT("Input"));
				return Pin ? *Pin : FCustomizableObjectScriptingPinInfo();
			};

			// The node rebuilds the pin with the pin data of its new type: a texture pin has the texture settings
			const FCustomizableObjectScriptingNodeInfo Changed = Scripting->SetPinType(Object, ParameterPath, TEXT("IMAGE"));
			const FCustomizableObjectScriptingPinInfo* Texture = FindPin(Changed, ParameterName, TEXT("Input"));
			TestTrue(TEXT("Texture pin, matched ignoring case"), Texture && Texture->PinType == TEXT("image"));
			const FCustomizableObjectScriptingPinDetails* TextureDetails = FindPinDetails(Changed, Texture);
			const bool bHasTextureSettings = TextureDetails && FindProperty(TextureDetails->Properties, TEXT("UVLayoutMode"))
				&& FindProperty(TextureDetails->Properties, TEXT("ReferenceTexture"));
			TestTrue(TEXT("Texture settings"), bHasTextureSettings);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Type undone"), GetParameter().PinType, FString(TEXT("float")));

			// The same type changes nothing
			Scripting->SetPinType(Object, ParameterPath, TEXT("float"));
			TestEqual(TEXT("Type kept"), GetParameter().PinType, FString(TEXT("float")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinType] Input pin '") + ParameterPath + TEXT("' cannot change its type to 'mesh'. Allowed types: "));
			Scripting->SetPinType(Object, ParameterPath, TEXT("mesh"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinType] Input pin '") + Modify.Name + TEXT(".Material' cannot change its type to 'color'. Allowed types: (none)"));
			Scripting->SetPinType(Object, Modify.Name + TEXT(".Material"), TEXT("color"), NAME_None, TEXT("Input"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinSubType] Input pin '") + ParameterPath + TEXT("' cannot change its subtype to 'overlayMaterial'. Allowed subtypes: (none)"));
			Scripting->SetPinType(Object, ParameterPath, TEXT("color"), TEXT("overlayMaterial"));
			TestEqual(TEXT("Nothing set when the subtype cannot be"), GetParameter().PinType, FString(TEXT("float")));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinType] PinType or PinSubType must be set."));
			Scripting->SetPinType(Object, ParameterPath, NAME_None);

			// As the Pin Type selector, which is disabled while the pin is linked
			const FCustomizableObjectScriptingNodeInfo Constant = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeFloatConstant"), {}, FVector2D(-900, 0));
			Scripting->AddLink(Object, Constant.Name + TEXT(".Float"), ParameterPath);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath] Input pin '") + ParameterPath + TEXT("' cannot change its type while it is linked"));
			Scripting->SetPinType(Object, ParameterPath, TEXT("color"));
			const FCustomizableObjectScriptingPinInfo Linked = GetParameter();
			TestTrue(TEXT("Linked pin keeps its type and link"), Linked.PinType == TEXT("float") && Linked.LinkedPinPaths.Num() == 1);
		});

		It(TEXT("changes the subtype of a Skeletal Mesh Component material slot pin, as the Pin Subtype entry of its context menu does, even if linked"), [this]()
		{
			// The node's "Add pin" button adds an Override material slot pin, which the context menu can change to an Overlay one
			UCustomizableObject* Object = CreateObject(TEXT("CO_PinSubType"));
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, 0));
			Scripting->AddPin(Object, Component.Name);
			const FCustomizableObjectScriptingNodeInfo WithSlot = Scripting->GetNodeInfo(Object, Component.Name);
			const FCustomizableObjectScriptingPinInfo* Slot = FindPinByDetails(WithSlot,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details) { return !Details.AllowedPinSubTypes.IsEmpty(); });
			const FCustomizableObjectScriptingPinDetails* SlotDetails = FindPinDetails(WithSlot, Slot);
			if (!TestNotNull(TEXT("Material slot pin with allowed subtypes"), SlotDetails))
			{
				return;
			}

			TestEqual(TEXT("New slot pin subtype"), SlotDetails->PinSubType, FString(TEXT("overrideMaterial")));
			const TConstArrayView<FName> AllowedSubTypes = SlotDetails->AllowedPinSubTypes;
			const bool bHasAllowedSubTypes = AllowedSubTypes.Contains(FName(TEXT("overrideMaterial"))) && AllowedSubTypes.Contains(FName(TEXT("overlayMaterial")));
			TestTrue(TEXT("Allowed subtypes"), bHasAllowedSubTypes);
			TestTrue(TEXT("No allowed types"), SlotDetails->AllowedPinTypes.IsEmpty());

			const FString SlotName = Slot->Name;
			const FString SlotType = Slot->PinType;
			auto GetSlot = [this, Object, &Component, &SlotName]()
			{
				const FCustomizableObjectScriptingNodeInfo Info = Scripting->GetNodeInfo(Object, Component.Name);
				const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Info, SlotName, TEXT("Input"));
				return Pin ? *Pin : FCustomizableObjectScriptingPinInfo();
			};

			auto GetSlotSubType = [this, Object, &Component, &SlotName]()
			{
				const FCustomizableObjectScriptingNodeInfo Info = Scripting->GetNodeInfo(Object, Component.Name);
				const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Info, SlotName, TEXT("Input"));
				const FCustomizableObjectScriptingPinDetails* Details = FindPinDetails(Info, Pin);
				FString SubType;
				if (Details)
				{
					SubType = Details->PinSubType;
				}

				return SubType;
			};

			const FCustomizableObjectScriptingNodeInfo Material = Scripting->AddNode(Object, TEXT("UCONodeMaterialConstant"), {}, FVector2D(-900, 0));
			Scripting->AddLink(Object, Material.Name + TEXT(".Material"), Slot->Path);

			Scripting->SetPinType(Object, Slot->Path, NAME_None, TEXT("overlayMaterial"));
			const FCustomizableObjectScriptingPinInfo Overlay = GetSlot();
			const FString OverlaySubType = GetSlotSubType();
			TestTrue(TEXT("Overlay slot, same type, still linked"), OverlaySubType == TEXT("overlayMaterial") && Overlay.PinType == SlotType && Overlay.LinkedPinPaths.Num() == 1);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinSubType] Input pin '") + Overlay.Path + TEXT("' cannot change its subtype to 'underlayMaterial'. Allowed subtypes: "));
			Scripting->SetPinType(Object, Overlay.Path, NAME_None, TEXT("underlayMaterial"));
			const FString KeptSubType = GetSlotSubType();
			TestEqual(TEXT("Subtype kept"), KeptSubType, FString(TEXT("overlayMaterial")));
		});
	});

	Describe(TEXT("Layouts"), [this]()
	{
		It(TEXT("selects the blocks an Edit Mesh Section patches, as its layout editor does"), [this]()
		{
			// A new Edit Mesh Section selects no block, so it patches nothing: a recreated graph lost the blocks of its source,
			// and the compiler dropped the patched images and their parameters
			UCustomizableObject* Object = CreateObject(TEXT("CO_EditLayout"));
			const FCustomizableObjectScriptingNodeInfo Edit = Scripting->AddNode(Object, TEXT("UCONodeModifierEditSkeletalMeshSection"), {}, FVector2D(-500, 0));
			auto GetLayout = [this, Object, &Edit]()
			{
				return Scripting->GetLayoutInfo(Object, Edit.Name, 0);
			};

			TestEqual(TEXT("One layout"), Edit.NumLayouts, 1);
			TestTrue(TEXT("No block selected"), GetLayout().Blocks.IsEmpty());

			Scripting->SetLayoutProperties(Object, Edit.Name, 0, { { TEXT("GridSize"), TEXT("(X=8,Y=8)") } });
			Scripting->AddLayoutBlock(Object, Edit.Name, 0, FIntPoint(0, 0), FIntPoint(4, 2), {});
			const FCustomizableObjectScriptingLayoutInfo SetLayout = GetLayout();
			TestEqual(TEXT("GridSize"), GetLayoutSetting(SetLayout, TEXT("GridSize")), FString(TEXT("(X=8,Y=8)")));
			const FCustomizableObjectScriptingPropertyInfo* GridSize = FindProperty(SetLayout.Properties, TEXT("GridSize"));
			TestTrue(TEXT("GridSize modified"), GridSize && GridSize->bIsModified);
			TestNull(TEXT("Blocks not listed as a setting"), FindProperty(SetLayout.Properties, TEXT("Blocks")));
			TestTrue(TEXT("Block set"), SetLayout.Blocks.Num() == 1 && GetBlockField(SetLayout.Blocks[0], TEXT("Min")) == TEXT("(X=0,Y=0)") && GetBlockField(SetLayout.Blocks[0], TEXT("Max")) == TEXT("(X=4,Y=2)"));
			FGuid BlockId;
			TestTrue(TEXT("Block given an Id"), SetLayout.Blocks.Num() == 1 && FGuid::Parse(SetLayout.Blocks[0].Id, BlockId) && BlockId.IsValid());

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestTrue(TEXT("Blocks undone"), GetLayout().Blocks.IsEmpty());
			TestTrue(TEXT("Undo the grid"), GEditor->UndoTransaction());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] GridSize must be powers of two"));
			Scripting->SetLayoutProperties(Object, Edit.Name, 0, { { TEXT("GridSize"), TEXT("(X=3,Y=4)") } });
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Block 0 "));
			Scripting->AddLayoutBlock(Object, Edit.Name, 0, FIntPoint(2, 0), FIntPoint(6, 2), {});
			AddExpectedErrorPlain(TEXT("has no settable property 'UVChannel'"));
			Scripting->SetLayoutProperties(Object, Edit.Name, 0, { { TEXT("UVChannel"), TEXT("1") } });
			AddExpectedErrorPlain(TEXT("has no settable property 'Blocks'"));
			Scripting->SetLayoutProperties(Object, Edit.Name, 0, { { TEXT("Blocks"), TEXT("()") } });
			AddExpectedErrorPlain(TEXT("[NotFound:LayoutIndex]"));
			Scripting->SetLayoutProperties(Object, Edit.Name, 1, { { TEXT("GridSize"), TEXT("(X=8,Y=8)") } });
			const FCustomizableObjectScriptingNodeInfo Parameter = AddFloatParameter(Object);
			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeNameOrPinPath]"));
			Scripting->SetLayoutProperties(Object, Parameter.Name, 0, { { TEXT("GridSize"), TEXT("(X=8,Y=8)") } });
			TestTrue(TEXT("Rejected values left the layout unchanged"), GetLayout().Blocks.IsEmpty());
		});

		It(TEXT("sets the layout of a Skeletal Mesh node's mesh pin, as its layout editor does"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_MeshPinLayout"));
			const FCustomizableObjectScriptingNodeInfo Mesh = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMesh"),
				{ { TEXT("SkeletalMesh"), TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube") } }, FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* MeshPin = FindPinByDetails(Mesh,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details)
				{
					return Pin.Direction == TEXT("Output") && Details.NumLayouts > 0;
				});
			if (!TestNotNull(TEXT("Mesh pin with layouts"), MeshPin))
			{
				return;
			}

			const FString PinPath = MeshPin->Path;
			Scripting->SetLayoutProperties(Object, PinPath, 0,
				{ { TEXT("PackingStrategy"), TEXT("Fixed") }, { TEXT("MaxGridSize"), TEXT("(X=8,Y=8)") }, { TEXT("GridSize"), TEXT("(X=8,Y=4)") } }, TEXT("Output"));
			TArray<FString> DefaultBlockIds;
			Algo::Transform(Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks, DefaultBlockIds, &FCustomizableObjectScriptingLayoutBlockInfo::Id);
			Scripting->RemoveLayoutBlocks(Object, PinPath, 0, DefaultBlockIds, TEXT("Output"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(8, 2), {}, TEXT("Output"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 2), FIntPoint(4, 4), { { TEXT("Priority"), TEXT("1") } }, TEXT("Output"));
			const FCustomizableObjectScriptingLayoutInfo SetLayout = Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output"));
			TestEqual(TEXT("PackingStrategy"), GetLayoutSetting(SetLayout, TEXT("PackingStrategy")), FString(TEXT("Fixed")));
			TestEqual(TEXT("MaxGridSize"), GetLayoutSetting(SetLayout, TEXT("MaxGridSize")), FString(TEXT("(X=8,Y=8)")));
			TestEqual(TEXT("GridSize"), GetLayoutSetting(SetLayout, TEXT("GridSize")), FString(TEXT("(X=8,Y=4)")));
			TestEqual(TEXT("Default AutomaticBlocksStrategy"), GetLayoutSetting(SetLayout, TEXT("AutomaticBlocksStrategy")), FString(TEXT("Rectangles")));
			TestTrue(TEXT("Two blocks"), SetLayout.Blocks.Num() == 2 && GetBlockField(SetLayout.Blocks[0], TEXT("Max")) == TEXT("(X=8,Y=2)")
				&& GetBlockField(SetLayout.Blocks[1], TEXT("Min")) == TEXT("(X=0,Y=2)") && GetBlockField(SetLayout.Blocks[1], TEXT("Max")) == TEXT("(X=4,Y=4)") && GetBlockField(SetLayout.Blocks[1], TEXT("Priority")) == TEXT("1"));

			// With the fixed strategy, the grid cannot outgrow its maximum
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] GridSize (X=16,Y=4) must not be larger than MaxGridSize"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=16,Y=4)") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("FirstLODToIgnore must be 0 or more"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("FirstLODToIgnore"), TEXT("-1") } }, TEXT("Output"));

			// Integers are decimal numbers: the engine's import reads value names of any enum ("two" as 1), and hex as 0
			AddExpectedErrorPlain(TEXT("'two' is not a valid int32 value for property 'FirstLODToIgnore'"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("FirstLODToIgnore"), TEXT("two") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("'(X=two,Y=4)' is not a valid FIntPoint value for property 'GridSize'"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=two,Y=4)") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("'(X=4.5,Y=4)' is not a valid FIntPoint value for property 'GridSize'"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=4.5,Y=4)") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("'0x10' is not a valid uint32 value for property 'Priority'"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), { { TEXT("Priority"), TEXT("0x10") } }, TEXT("Output"));

			// A path to no texture imports as none: refused, not set as no mask
			AddExpectedErrorPlain(TEXT("no such object of that class"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), { { TEXT("Mask"), TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube") } }, TEXT("Output"));
			const FCustomizableObjectScriptingLayoutBlockInfo NoMask = Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), { { TEXT("Mask"), TEXT("None") } }, TEXT("Output"));
			TestTrue(TEXT("Mask None accepted"), !NoMask.Id.IsEmpty() && !NoMask.bHasMask);
			TestEqual(TEXT("Only the valid block added"), Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks.Num(), 3);
		});

		It(TEXT("previews, consolidates, adds, edits and removes the blocks of a mesh pin's layout, as its layout editor does"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_LayoutBlocks"));
			const FCustomizableObjectScriptingNodeInfo Mesh = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeSkeletalMesh"),
				{ { TEXT("SkeletalMesh"), TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube") } }, FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* MeshPin = FindPinByDetails(Mesh,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details)
				{
					return Pin.Direction == TEXT("Output") && Details.NumLayouts > 0;
				});
			if (!TestNotNull(TEXT("Mesh pin with layouts"), MeshPin))
			{
				return;
			}

			const FString PinPath = MeshPin->Path;
			auto GetBlocks = [this, Object, &PinPath]()
			{
				return Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks;
			};

			auto GetBlockIds = [](const TArray<FCustomizableObjectScriptingLayoutBlockInfo>& Blocks)
			{
				TArray<FString> Ids;
				Algo::Transform(Blocks, Ids, &FCustomizableObjectScriptingLayoutBlockInfo::Id);
				return Ids;
			};

			// A new layout has one block covering the grid
			Scripting->RemoveLayoutBlocks(Object, PinPath, 0, GetBlockIds(Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks), TEXT("Output"));

			// Without blocks, the UVs all get automatic blocks
			const FCustomizableObjectScriptingLayoutUVInfo Preview = Scripting->GetLayoutUVInfo(Object, PinPath, 0, TEXT("Output"));
			TestEqual(TEXT("Grid size"), Preview.GridSize, FIntPoint(4, 4));
			TestTrue(TEXT("Used cells, inside the grid"), !Preview.UsedCells.IsEmpty() && Algo::AllOf(Preview.UsedCells, [](const FIntPoint& Cell)
			{
				return Cell.X >= 0 && Cell.Y >= 0 && Cell.X < 4 && Cell.Y < 4;
			}));
			TestTrue(TEXT("Without blocks, every used cell is unassigned"), Preview.UnassignedCells == Preview.UsedCells);
			TestTrue(TEXT("UVs of the layout's own mesh"), Preview.UVsSourceNode.IsEmpty() && Preview.UVsSourceAsset.IsEmpty());
			TestTrue(TEXT("Automatic blocks"), Preview.AutomaticBlocks.Num() > 0);
			// A UV of 1 falls in the cell after the grid's last (NodeLayout's TODO), so Max is not checked against the grid size
			TestTrue(TEXT("Non-empty automatic blocks, without masks"), Algo::AllOf(Preview.AutomaticBlocks, [this](const FCustomizableObjectScriptingLayoutBlockInfo& Block)
			{
				const FIntPoint Min = GetBlockCell(Block, TEXT("Min"));
				const FIntPoint Max = GetBlockCell(Block, TEXT("Max"));
				return Min.X >= 0 && Min.Y >= 0 && Min.X < Max.X && Min.Y < Max.Y && !Block.bHasMask && Block.Id.IsEmpty();
			}));

			const TArray<FCustomizableObjectScriptingLayoutBlockInfo> Consolidated = Scripting->AddAutomaticLayoutBlocks(Object, PinPath, 0, TEXT("Output"));
			TestEqual(TEXT("Automatic blocks consolidated"), Consolidated.Num(), Preview.AutomaticBlocks.Num());
			TestTrue(TEXT("Consolidated blocks returned as stored"), GetBlockIds(Consolidated) == GetBlockIds(GetBlocks()));
			const FCustomizableObjectScriptingLayoutUVInfo ConsolidatedUVInfo = Scripting->GetLayoutUVInfo(Object, PinPath, 0, TEXT("Output"));
			TestEqual(TEXT("No automatic blocks left"), ConsolidatedUVInfo.AutomaticBlocks.Num(), 0);
			TestEqual(TEXT("No unassigned cells left"), ConsolidatedUVInfo.UnassignedCells.Num(), 0);
			TestTrue(TEXT("Undo consolidation"), GEditor->UndoTransaction());
			TestEqual(TEXT("Consolidation undone"), GetBlocks().Num(), 0);

			// A block past the grid (a UV of 1 makes automatic blocks past it) does not stop editing the others
			const TArray<FCustomizableObjectScriptingLayoutBlockInfo> WithOutside = Scripting->AddAutomaticLayoutBlocks(Object, PinPath, 0, TEXT("Output"));
			TestTrue(TEXT("A consolidated block past the grid"), WithOutside.ContainsByPredicate([this](const FCustomizableObjectScriptingLayoutBlockInfo& Block)
			{
				const FIntPoint Max = GetBlockCell(Block, TEXT("Max"));
				return Max.X > 4 || Max.Y > 4;
			}));
			TestFalse(TEXT("Block added next to a block past the grid"), Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), {}, TEXT("Output")).Id.IsEmpty());
			TestTrue(TEXT("Undo block"), GEditor->UndoTransaction());
			TestTrue(TEXT("Undo consolidation again"), GEditor->UndoTransaction());
			TestEqual(TEXT("Back to no blocks"), GetBlocks().Num(), 0);

			const FCustomizableObjectScriptingLayoutBlockInfo Added = Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), { { TEXT("Priority"), TEXT("2") } }, TEXT("Output"));
			TestTrue(TEXT("Block added with its fields"), GetBlockField(Added, TEXT("Min")) == TEXT("(X=0,Y=0)") && GetBlockField(Added, TEXT("Max")) == TEXT("(X=1,Y=1)") && GetBlockField(Added, TEXT("Priority")) == TEXT("2") && !Added.Id.IsEmpty());
			const FCustomizableObjectScriptingPropertyInfo* AddedPriority = FindProperty(Added.Properties, TEXT("Priority"));
			const FCustomizableObjectScriptingPropertyInfo* AddedMask = FindProperty(Added.Properties, TEXT("Mask"));
			TestTrue(TEXT("Block fields listed with what is modified"), AddedPriority && AddedPriority->bIsModified && AddedMask && !AddedMask->bIsModified);
			const TArray<FString> Ids = GetBlockIds(GetBlocks());
			if (!TestTrue(TEXT("Block added, with the returned Id"), Ids.Num() == 1 && Ids[0] == Added.Id))
			{
				return;
			}

			// A partial struct only sets the fields it lists
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Max"), TEXT("(X=2)") }, { TEXT("Priority"), TEXT("3") } }, TEXT("Output"));
			const TArray<FCustomizableObjectScriptingLayoutBlockInfo> Edited = GetBlocks();
			TestTrue(TEXT("Block edited"), Edited.Num() == 1 && GetBlockField(Edited[0], TEXT("Max")) == TEXT("(X=2,Y=1)") && GetBlockField(Edited[0], TEXT("Priority")) == TEXT("3"));
			TestTrue(TEXT("Block Id kept"), GetBlockIds(Edited) == Ids);

			// GetLayoutInfo reads what the writes set, with the same arguments
			const FCustomizableObjectScriptingLayoutInfo Layout = Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output"));
			TestTrue(TEXT("GetLayoutInfo reads the blocks"), GetBlockIds(Layout.Blocks) == Ids && GetBlockField(Layout.Blocks[0], TEXT("Max")) == TEXT("(X=2,Y=1)") && GetBlockField(Layout.Blocks[0], TEXT("Priority")) == TEXT("3"));
			TestEqual(TEXT("GetLayoutInfo reads the settings"), GetLayoutSetting(Layout, TEXT("GridSize")), FString(TEXT("(X=4,Y=4)")));
			AddExpectedErrorPlain(TEXT("[NotFound:LayoutIndex]"));
			Scripting->GetLayoutInfo(Object, PinPath, 5, TEXT("Output"));

			// A new GridSize without Blocks moves the blocks to keep covering the same UVs, as the layout editor does
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=8,Y=8)") } }, TEXT("Output"));
			const FCustomizableObjectScriptingLayoutInfo Larger = Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output"));
			TestTrue(TEXT("Blocks scaled to a larger grid"), GetBlockIds(Larger.Blocks) == Ids && GetBlockField(Larger.Blocks[0], TEXT("Min")) == TEXT("(X=0,Y=0)") && GetBlockField(Larger.Blocks[0], TEXT("Max")) == TEXT("(X=4,Y=2)"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=2,Y=1)") } }, TEXT("Output"));
			const FCustomizableObjectScriptingLayoutInfo Smaller = Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output"));
			TestTrue(TEXT("Blocks scaled to a smaller grid, rounded outwards"), GetBlockIds(Smaller.Blocks) == Ids && GetBlockField(Smaller.Blocks[0], TEXT("Max")) == TEXT("(X=1,Y=1)"));
			TestTrue(TEXT("Undo smaller grid"), GEditor->UndoTransaction());
			TestTrue(TEXT("Undo larger grid"), GEditor->UndoTransaction());
			TestTrue(TEXT("Grid changes undone"), GetBlockField(Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks[0], TEXT("Max")) == TEXT("(X=2,Y=1)"));

			// A smaller GridSize that would make separate blocks overlap is refused: the second would get no vertices in the shared cells
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(2, 0), FIntPoint(4, 1), {}, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] The new GridSize would make blocks 0 and 1 overlap"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("GridSize"), TEXT("(X=1,Y=1)") } }, TEXT("Output"));
			const FCustomizableObjectScriptingLayoutInfo NotShrunk = Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output"));
			TestTrue(TEXT("Overlapping grid not set"), GetLayoutSetting(NotShrunk, TEXT("GridSize")) == TEXT("(X=4,Y=4)") && NotShrunk.Blocks.Num() == 2
				&& GetBlockField(NotShrunk.Blocks[1], TEXT("Min")) == TEXT("(X=2,Y=0)"));
			TestTrue(TEXT("Undo second block"), GEditor->UndoTransaction());
			TestEqual(TEXT("Second block undone"), Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks.Num(), 1);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Block 0 (Min=(X=0,Y=0), Max=(X=5,Y=1)) must be a rectangle"));
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Max"), TEXT("(X=5,Y=1)") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Block 0 Priority must be from 0 to 2147483647."));
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Priority"), TEXT("2147483648") } }, TEXT("Output"));
			// Out of the uint32 range: refused when read, not wrapped (-1 as 4294967295, 4294967297 as 1)
			AddExpectedErrorPlain(TEXT("'-1' is not a valid uint32 value for property 'Priority'"));
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Priority"), TEXT("-1") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("'4294967297' is not a valid uint32 value for property 'Priority'"));
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Priority"), TEXT("4294967297") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[NotFound:Properties] Layout blocks have no settable field 'Id'"));
			Scripting->SetLayoutBlockProperties(Object, PinPath, 0, Ids, { { TEXT("Id"), FGuid::NewGuid().ToString() } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[NotFound:BlockIds]"));
			Scripting->RemoveLayoutBlocks(Object, PinPath, 0, { FGuid::NewGuid().ToString() }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:BlockIds]"));
			Scripting->RemoveLayoutBlocks(Object, PinPath, 0, {}, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Block 1 "));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(3, 3), FIntPoint(5, 4), {}, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("[NotFound:Properties] Layout blocks have no settable field 'Min' here"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), { { TEXT("Min"), TEXT("(X=1,Y=0)") } }, TEXT("Output"));
			const TArray<FCustomizableObjectScriptingLayoutBlockInfo> Unchanged = GetBlocks();
			TestTrue(TEXT("Rejected values left the blocks unchanged"), GetBlockIds(Unchanged) == Ids && GetBlockField(Unchanged[0], TEXT("Max")) == TEXT("(X=2,Y=1)"));

			Scripting->RemoveLayoutBlocks(Object, PinPath, 0, Ids, TEXT("Output"));
			TestEqual(TEXT("Block removed"), Scripting->GetLayoutInfo(Object, PinPath, 0, TEXT("Output")).Blocks.Num(), 0);
			TestTrue(TEXT("Undo removal"), GEditor->UndoTransaction());
			TestTrue(TEXT("Removal undone"), GetBlockIds(GetBlocks()) == Ids);

			// The layout editor offers neither for these layouts
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("AutomaticBlocksStrategy"), TEXT("UVIslands") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("has the UVIslands AutomaticBlocksStrategy: only Rectangles makes blocks to consolidate"));
			Scripting->AddAutomaticLayoutBlocks(Object, PinPath, 0, TEXT("Output"));
			Scripting->SetLayoutProperties(Object, PinPath, 0, { { TEXT("PackingStrategy"), TEXT("Overlay") } }, TEXT("Output"));
			AddExpectedErrorPlain(TEXT("has the Overlay PackingStrategy, which ignores blocks"));
			Scripting->AddLayoutBlock(Object, PinPath, 0, FIntPoint(0, 0), FIntPoint(1, 1), {}, TEXT("Output"));
		});

		It(TEXT("previews the layout of an Edit Mesh Section without a mesh to modify"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ModifierLayoutPreview"));
			const FCustomizableObjectScriptingNodeInfo Edit = Scripting->AddNode(Object, TEXT("UCONodeModifierEditSkeletalMeshSection"), {}, FVector2D(-500, 0));

			// No mesh section has the tags the modifier requires, so there are no UVs to show
			const FCustomizableObjectScriptingLayoutUVInfo Preview = Scripting->GetLayoutUVInfo(Object, Edit.Name, 0);
			TestEqual(TEXT("No used cells"), Preview.UsedCells.Num(), 0);
			TestTrue(TEXT("No layout the UVs are from"), Preview.UVsSourceNode.IsEmpty() && Preview.UVsSourceAsset.IsEmpty());
			TestEqual(TEXT("No automatic blocks"), Preview.AutomaticBlocks.Num(), 0);

			AddExpectedErrorPlain(TEXT("has no mesh to make blocks from its UVs"));
			Scripting->AddAutomaticLayoutBlocks(Object, Edit.Name, 0);
			AddExpectedErrorPlain(TEXT("[NotFound:LayoutIndex]"));
			Scripting->GetLayoutUVInfo(Object, Edit.Name, 1);
		});
	});

	Describe(TEXT("Links"), [this]()
	{
		It(TEXT("links and unlinks an output pin and an input pin"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Links"));
			const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, -300));
			const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Components = FindPin(BaseNode, TEXT("Components"), TEXT("Input"));
			const FCustomizableObjectScriptingPinInfo* Output = Component.Pins.FindByPredicate(
				[&](const FCustomizableObjectScriptingPinInfo& Pin) { return Components && Pin.Direction == TEXT("Output") && Pin.PinType == Components->PinType; });
			if (!TestNotNull(TEXT("Component output pin"), Output))
			{
				return;
			}

			Scripting->AddLink(Object, Output->Path, Components->Path);
			const FCustomizableObjectScriptingGraphInfo Linked = Scripting->GetGraphInfo(Object);
			TestTrue(TEXT("Link listed"), Linked.Links.ContainsByPredicate([&](const FCustomizableObjectScriptingLinkInfo& Link)
			{
				return Link.OutputPinPath == Output->Path && Link.InputPinPath == Components->Path;
			}));

			const FCustomizableObjectScriptingNodeInfo LinkedBaseNode = GetBaseNode(Object); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* LinkedPin = FindPin(LinkedBaseNode, TEXT("Components"), TEXT("Input"));
			TestTrue(TEXT("Pin lists the link"), LinkedPin && LinkedPin->LinkedPinPaths.Contains(Output->Path));

			Scripting->RemoveLink(Object, Output->Path, Components->Path);
			TestTrue(TEXT("Link removed"), Scripting->GetGraphInfo(Object).Links.IsEmpty());

			AddExpectedErrorPlain(TEXT("[NotFound:InputPinPath]"));
			Scripting->RemoveLink(Object, Output->Path, Components->Path);
		});

		It(TEXT("lists a pin its node rebuilt away while linked as orphaned, as the graph editor does, and only removes its links"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_OrphanedPin"));
			const FCustomizableObjectScriptingNodeInfo Interpolate = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTextureInterpolate"),
				{ { TEXT("NumTargets"), TEXT("2") } }, FVector2D::ZeroVector);
			const FCustomizableObjectScriptingNodeInfo Texture = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTexture"), {}, FVector2D(-400, 0));
			const FString Output = Texture.Name + TEXT(".Texture");
			Scripting->AddLink(Object, Output, Interpolate.Name + TEXT(".Target 1"));
			Scripting->SetNodeProperties(Object, Interpolate.Name, { { TEXT("NumTargets"), TEXT("1") } });

			const FString Orphaned = Interpolate.Name + TEXT(".Target 1 (orphaned)");
			const FCustomizableObjectScriptingNodeInfo Rebuilt = Scripting->GetNodeInfo(Object, Interpolate.Name);
			const int32 Index = Rebuilt.Pins.IndexOfByPredicate([&Orphaned](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == Orphaned; });
			if (!TestTrue(TEXT("Orphaned pin listed"), Rebuilt.PinDetails.IsValidIndex(Index)))
			{
				return;
			}

			TestTrue(TEXT("Flagged, and still linked"), Rebuilt.PinDetails[Index].bIsOrphaned && Rebuilt.Pins[Index].LinkedPinPaths == TArray<FString>{ Output });
			TestTrue(TEXT("Link listed with the orphaned pin's path"), Scripting->GetGraphInfo(Object).Links.ContainsByPredicate([&](const FCustomizableObjectScriptingLinkInfo& Link)
			{
				return Link.OutputPinPath == Output && Link.InputPinPath == Orphaned;
			}));

			AddExpectedErrorPlain(FString::Printf(TEXT("[InvalidArgument:InputPinPath] '%s' is an orphaned pin"), *Orphaned));
			Scripting->AddLink(Object, Output, Orphaned);

			Scripting->RemoveLink(Object, Output, Orphaned);
			TestTrue(TEXT("Link removed"), Scripting->GetGraphInfo(Object).Links.IsEmpty());
		});

		It(TEXT("numbers an orphaned pin whose path live pins' names already have, e.g. enum options, so that all can be addressed"), [this]()
		{
			// A switch over an enum with the options "Hat", "Hat (orphaned)" and "Hat (orphaned)#0", whose "Hat" pin is linked
			UCustomizableObject* Object = CreateObject(TEXT("CO_OrphanedPinPath"));
			const FCustomizableObjectScriptingNodeInfo Enum = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeEnumParameter"),
				{ { TEXT("ParameterName"), TEXT("Pick") }, { TEXT("Values"), TEXT("((Name=\"Hat\"),(Name=\"Hat (orphaned)\"),(Name=\"Hat (orphaned)#0\"))") } }, FVector2D(-800, 0));
			const FCustomizableObjectScriptingNodeInfo Switch = Scripting->AddNode(Object, TEXT("UCONodeSwitch"), { { TEXT("PinType"), TEXT("float") } }, FVector2D(-400, 0));
			const FCustomizableObjectScriptingNodeInfo Constant = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeFloatConstant"), {}, FVector2D(-800, 300));
			const FString Output = Constant.Name + TEXT(".Float");
			Scripting->AddLink(Object, Enum.Name + TEXT(".Enum"), Switch.Name + TEXT(".Switch Parameter"));
			Scripting->AddLink(Object, Output, Switch.Name + TEXT(".Hat"));

			// Without the "Hat" option, the switch's rebuild orphans its linked "Hat" pin
			Scripting->SetNodeProperties(Object, Enum.Name, { { TEXT("Values"), TEXT("((Name=\"Hat (orphaned)\"),(Name=\"Hat (orphaned)#0\"),(Name=\"Cape\"))") } });
			Scripting->SetNodeProperties(Object, Switch.Name, { { TEXT("PinType"), TEXT("float") } });

			const FCustomizableObjectScriptingNodeInfo Rebuilt = Scripting->GetNodeInfo(Object, Switch.Name);
			const FString Live = Switch.Name + TEXT(".Hat (orphaned)");
			const FString NumberedLive = Switch.Name + TEXT(".Hat (orphaned)#0");
			const FString Orphaned = Switch.Name + TEXT(".Hat (orphaned)#1");
			auto FindPin = [&Rebuilt](const FString& Path) { return Rebuilt.Pins.FindByPredicate([&Path](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == Path; }); };
			const FCustomizableObjectScriptingPinInfo* LivePin = FindPin(Live);
			const FCustomizableObjectScriptingPinInfo* NumberedLivePin = FindPin(NumberedLive);
			const FCustomizableObjectScriptingPinInfo* OrphanedPin = FindPin(Orphaned);
			if (!TestNotNull(TEXT("Live pin"), LivePin) || !TestNotNull(TEXT("Live pin named as a numbered path"), NumberedLivePin)
				|| !TestNotNull(TEXT("Orphaned pin, numbered past both"), OrphanedPin))
			{
				return;
			}

			TestTrue(TEXT("Only the orphaned pin linked"), LivePin->LinkedPinPaths.IsEmpty() && NumberedLivePin->LinkedPinPaths.IsEmpty()
				&& OrphanedPin->LinkedPinPaths == TArray<FString>{ Output });

			// Each path addresses its own pin
			Scripting->AddLink(Object, Output, Live);
			Scripting->RemoveLink(Object, Output, Orphaned);
			const FCustomizableObjectScriptingGraphInfo Graph = Scripting->GetGraphInfo(Object);
			TestTrue(TEXT("Linked to the live pin, unlinked from the orphaned one"), Graph.Links.ContainsByPredicate([&](const FCustomizableObjectScriptingLinkInfo& Link)
			{
				return Link.OutputPinPath == Output && Link.InputPinPath == Live;
			}) && !Graph.Links.ContainsByPredicate([&](const FCustomizableObjectScriptingLinkInfo& Link)
			{
				return Link.InputPinPath == Orphaned;
			}));
		});

		It(TEXT("removes every link of a pin and counts them, as one undo step"), [this]()
		{
			// Components is an array input: both component nodes link to it
			UCustomizableObject* Object = CreateObject(TEXT("CO_RemoveAllLinks"));
			const FCustomizableObjectScriptingNodeInfo BaseNode = GetBaseNode(Object); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Components = FindPin(BaseNode, TEXT("Components"), TEXT("Input"));
			if (!TestNotNull(TEXT("Components pin"), Components))
			{
				return;
			}

			TArray<FString> OutputPaths;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				const FCustomizableObjectScriptingNodeInfo Component = Scripting->AddNode(Object, TEXT("UCONodeComponentSkeletalMesh"), {}, FVector2D(-400, -300 + 200 * Index));
				const FCustomizableObjectScriptingPinInfo* Output = Component.Pins.FindByPredicate(
					[&](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output") && Pin.PinType == Components->PinType; });
				if (!TestNotNull(TEXT("Component output pin"), Output))
				{
					return;
				}

				Scripting->AddLink(Object, Output->Path, Components->Path);
				OutputPaths.Add(Output->Path);
			}

			TestEqual(TEXT("Two links"), Scripting->GetGraphInfo(Object).Links.Num(), 2);
			TestEqual(TEXT("Links removed"), Scripting->RemoveAllLinks(Object, Components->Path, TEXT("Input")), 2);
			TestTrue(TEXT("No link left"), Scripting->GetGraphInfo(Object).Links.IsEmpty());
			TestEqual(TEXT("Nothing to remove"), Scripting->RemoveAllLinks(Object, Components->Path), 0);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Both links back after one undo"), Scripting->GetGraphInfo(Object).Links.Num(), 2);

			// From the output side, without a Direction
			TestEqual(TEXT("Output pin link removed"), Scripting->RemoveAllLinks(Object, OutputPaths[0]), 1);
			TestEqual(TEXT("The other link kept"), Scripting->GetGraphInfo(Object).Links.Num(), 1);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
			TestEqual(TEXT("Invalid pin path"), Scripting->RemoveAllLinks(Object, TEXT("NoPinPath")), 0);
		});

		It(TEXT("shows a hidden pin it links, as a linked pin cannot be hidden"), [this]()
		{
			// The material parameters of a Mesh Section node are hidden until used
			UCustomizableObject* Object = CreateObject(TEXT("CO_HiddenPin"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial") } }, FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* HiddenColor = FindPinByDetails(Section,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details)
				{
					return Pin.Direction == TEXT("Input") && Pin.PinType == TEXT("color") && Details.bIsHidden;
				});
			if (!TestNotNull(TEXT("Hidden color input of the section"), HiddenColor))
			{
				return;
			}

			const FCustomizableObjectScriptingNodeInfo Color = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D(-900, 0));
			Scripting->AddLink(Object, Color.Name + TEXT(".Color"), HiddenColor->Path);

			const FCustomizableObjectScriptingNodeInfo Linked = Scripting->GetNodeInfo(Object, Section.Name); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Linked, HiddenColor->Name, TEXT("Input"));
			const FCustomizableObjectScriptingPinDetails* Details = FindPinDetails(Linked, Pin);
			const bool bLinkedAndShown = Details && !Details->bIsHidden && Pin->LinkedPinPaths.Contains(Color.Name + TEXT(".Color"));
			TestTrue(TEXT("Pin linked and shown"), bLinkedAndShown);
		});

		It(TEXT("shows a hidden pin it links when linking rebuilds the node's pins"), [this]()
		{
			// Linking a texture to a passthrough image pin of a Mesh Section node changes the pin's mode, which reconstructs
			// the node and trashes the pins AddLink was given
			UCustomizableObject* Object = CreateObject(TEXT("CO_HiddenPinReconstruct"));
			const FCustomizableObjectScriptingNodeInfo Section = Scripting->AddNode(Object, TEXT("UCONodeSkeletalMeshSection"),
				{ { TEXT("Material"), TEXT("/Engine/EngineMaterials/EmissiveTexturedMaterial.EmissiveTexturedMaterial") }, { TEXT("TextureParametersMode"), TEXT("Passthrough") } },
				FVector2D(-500, 0));
			const FCustomizableObjectScriptingPinInfo* HiddenImage = FindPinByDetails(Section,
				[](const FCustomizableObjectScriptingPinInfo& Pin, const FCustomizableObjectScriptingPinDetails& Details)
				{
					return Pin.Direction == TEXT("Input") && Pin.PinType == TEXT("passThroughParameterImage") && Details.bIsHidden;
				});
			if (!TestNotNull(TEXT("Hidden passthrough image input of the section"), HiddenImage))
			{
				return;
			}

			const FCustomizableObjectScriptingNodeInfo Texture = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeTexture"),
				{ { TEXT("Texture"), TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture") } }, FVector2D(-900, 0));
			const FCustomizableObjectScriptingPinInfo* TextureOutput = Texture.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output"); });
			if (!TestNotNull(TEXT("Texture output"), TextureOutput))
			{
				return;
			}

			Scripting->AddLink(Object, TextureOutput->Path, HiddenImage->Path);

			const FCustomizableObjectScriptingNodeInfo Linked = Scripting->GetNodeInfo(Object, Section.Name); // FindPin points into it
			const FCustomizableObjectScriptingPinInfo* Pin = FindPin(Linked, HiddenImage->Name, TEXT("Input"));
			const FCustomizableObjectScriptingPinDetails* Details = FindPinDetails(Linked, Pin);
			const bool bLinkedAndShown = Details && Pin && !Details->bIsHidden && Pin->LinkedPinPaths.Contains(TextureOutput->Path);
			TestTrue(TEXT("Pin linked and shown"), bLinkedAndShown);
			TestTrue(TEXT("Pin now in Mutable mode"), Pin && Pin->PinType == TEXT("image"));
		});

		It(TEXT("numbers pins that share a name, links each by number, and raises on the plain name"), [this]()
		{
			// A switch has one input per option of its Enum Parameter, named after the option, and option names can repeat
			UCustomizableObject* Object = CreateObject(TEXT("CO_RepeatedPinName"));
			const FCustomizableObjectScriptingNodeInfo Enum = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeEnumParameter"),
				{ { TEXT("ParameterName"), TEXT("Skin") }, { TEXT("Values"), TEXT("((Name=\"Red\"),(Name=\"Red\"))") } }, FVector2D(-900, 0));
			const FCustomizableObjectScriptingNodeInfo Switch = Scripting->AddNode(Object, TEXT("UCONodeSwitch"), { { TEXT("PinType"), TEXT("color") } }, FVector2D(-500, 0));
			Scripting->AddLink(Object, Enum.Name + TEXT(".Enum"), Switch.Name + TEXT(".Switch Parameter"));
			const FCustomizableObjectScriptingNodeInfo Color = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D(-900, 200));
			const FString ColorOutput = Color.Name + TEXT(".Color");
			const FString FirstRed = Switch.Name + TEXT(".Red#0");
			const FString SecondRed = Switch.Name + TEXT(".Red#1");

			const FCustomizableObjectScriptingNodeInfo Numbered = Scripting->GetNodeInfo(Object, Switch.Name);
			TArray<FString> InputPaths;
			for (const FCustomizableObjectScriptingPinInfo& Pin : Numbered.Pins)
			{
				if (Pin.Direction == TEXT("Input"))
				{
					InputPaths.Add(Pin.Path);
				}
			}

			TestEqual(TEXT("Input paths"), InputPaths, TArray<FString>{ Switch.Name + TEXT(".Switch Parameter"), FirstRed, SecondRed });

			Scripting->AddLink(Object, ColorOutput, SecondRed);
			const FCustomizableObjectScriptingNodeInfo Linked = Scripting->GetNodeInfo(Object, Switch.Name);
			auto FindByPath = [&Linked](const FString& Path) { return Linked.Pins.FindByPredicate([&](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Path == Path; }); };
			const FCustomizableObjectScriptingPinInfo* First = FindByPath(FirstRed);
			const FCustomizableObjectScriptingPinInfo* Second = FindByPath(SecondRed);
			TestTrue(TEXT("Second Red linked"), Second && Second->LinkedPinPaths.Contains(ColorOutput));
			TestTrue(TEXT("First Red not linked"), First && First->LinkedPinPaths.IsEmpty());
			auto HasLinkToSecondRed = [&]()
			{
				return Scripting->GetGraphInfo(Object).Links.ContainsByPredicate(
					[&](const FCustomizableObjectScriptingLinkInfo& Link) { return Link.OutputPinPath == ColorOutput && Link.InputPinPath == SecondRed; });
			};

			TestTrue(TEXT("Graph link uses the numbered path"), HasLinkToSecondRed());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:InputPinPath]"));
			Scripting->AddLink(Object, ColorOutput, Switch.Name + TEXT(".Red"));
			AddExpectedErrorPlain(TEXT("[NotFound:InputPinPath]"));
			Scripting->AddLink(Object, ColorOutput, Switch.Name + TEXT(".Red#2"));

			Scripting->RemoveLink(Object, ColorOutput, SecondRed);
			TestFalse(TEXT("Link removed by number"), HasLinkToSecondRed());
		});

		It(TEXT("raises on invalid pin paths, unknown pins and incompatible pins"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_LinkErrors"));
			const FCustomizableObjectScriptingNodeInfo Node = AddFloatParameter(Object);
			const FString ComponentsPath = GetBaseNode(Object).Name + TEXT(".Components");
			const FCustomizableObjectScriptingPinInfo* FloatOutput = Node.Pins.FindByPredicate(
				[](const FCustomizableObjectScriptingPinInfo& Pin) { return Pin.Direction == TEXT("Output"); });

			AddExpectedErrorPlain(TEXT("[InvalidArgument:OutputPinPath]"));
			Scripting->AddLink(Object, TEXT("NoDotHere"), ComponentsPath);

			AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath]"));
			Scripting->AddLink(Object, Node.Name + TEXT(".NoSuchPin"), ComponentsPath);

			if (TestNotNull(TEXT("Float output pin"), FloatOutput))
			{
				AddExpectedErrorPlain(TEXT("[InvalidArgument:InputPinPath] Cannot link"));
				Scripting->AddLink(Object, FloatOutput->Path, ComponentsPath);
			}

			TestTrue(TEXT("No links"), Scripting->GetGraphInfo(Object).Links.IsEmpty());
		});
	});

	Describe(TEXT("MacroLibraries"), [this]() -> void
	{
		It(TEXT("creates a library holding one macro with the given name"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Create"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			const FCustomizableObjectScriptingMacroLibraryInfo Info = Scripting->GetMacroLibraryInfo(Library);
			if (TestEqual(TEXT("One macro"), Info.Macros.Num(), 1))
			{
				TestEqual(TEXT("Its name"), Info.Macros[0].Name, FString(TEXT("Arm")));
				TestTrue(TEXT("No variables"), Info.Macros[0].Inputs.IsEmpty() && Info.Macros[0].Outputs.IsEmpty());
			}

			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"));
			TestNull(TEXT("Second library at a taken path"), Scripting->CreateMacroLibrary(Folder / TEXT("ML_Create"), TEXT("Arm")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:MacroName]"));
			TestNull(TEXT("No macro name"), Scripting->CreateMacroLibrary(Folder / TEXT("ML_NoName"), TEXT("")));
		});

		It(TEXT("adds, renames and removes macros, keeping their names unique"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Macros"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			TestEqual(TEXT("Added"), Scripting->AddMacro(Library, TEXT("Leg")).Name, FString(TEXT("Leg")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:MacroName] Another macro of this library is named"));
			TestTrue(TEXT("Taken name refused, ignoring case"), Scripting->AddMacro(Library, TEXT("leg")).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:MacroName] A name can have at most"));
			TestTrue(TEXT("Too long name refused"), Scripting->AddMacro(Library, FString::ChrN(NAME_SIZE + 10, TEXT('a'))).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Another macro of this library is named"));
			Scripting->SetMacroProperties(Library, TEXT("Leg"), { { TEXT("Name"), TEXT("Arm") } });

			Scripting->SetMacroProperties(Library, TEXT("Leg"), { { TEXT("Name"), TEXT("Legs") }, { TEXT("Description"), TEXT("Both legs") } });
			const FCustomizableObjectScriptingMacroLibraryInfo Info = Scripting->GetMacroLibraryInfo(Library);
			if (TestEqual(TEXT("Two macros"), Info.Macros.Num(), 2))
			{
				TestEqual(TEXT("Renamed"), Info.Macros[1].Name, FString(TEXT("Legs")));
				TestEqual(TEXT("Description set"), Info.Macros[1].Description, FString(TEXT("Both legs")));
			}

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestNotNull(TEXT("Rename undone"), Library->FindMacro(TEXT("Leg")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Macros have no setting"));
			Scripting->SetMacroProperties(Library, TEXT("Leg"), { { TEXT("Color"), TEXT("Red") } });

			Scripting->RemoveMacro(Library, TEXT("Leg"));
			TestNull(TEXT("Removed"), Library->FindMacro(TEXT("Leg")));

			AddExpectedErrorPlain(TEXT("[NotFound:MacroName] No macro 'Leg'"));
			Scripting->RemoveMacro(Library, TEXT("Leg"));
		});

		It(TEXT("puts back a refused name set directly on the macro's property"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_SafetyNet"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			Scripting->AddMacro(Library, TEXT("Leg"));
			UCustomizableObjectMacro* Macro = Library->FindMacro(TEXT("Leg"));
			FProperty* NameProperty = UCustomizableObjectMacro::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UCustomizableObjectMacro, Name));
			if (!TestNotNull(TEXT("Macro"), Macro) || !TestNotNull(TEXT("Name property"), NameProperty))
			{
				return;
			}

			AddExpectedMessagePlain(TEXT("keeps its name"), ELogVerbosity::Warning);
			Macro->PreEditChange(NameProperty);
			Macro->Name = TEXT("Arm");
			FPropertyChangedEvent Event(NameProperty);
			Macro->PostEditChangeProperty(Event);
			TestEqual(TEXT("Name put back"), Macro->Name.ToString(), FString(TEXT("Leg")));

			// The library's first macro, which FindMacro finds before the other macro with its new Name
			UCustomizableObjectMacro* FirstMacro = Library->FindMacro(TEXT("Arm"));
			if (!TestNotNull(TEXT("First macro"), FirstMacro))
			{
				return;
			}

			AddExpectedMessagePlain(TEXT("keeps its name"), ELogVerbosity::Warning);
			FirstMacro->PreEditChange(NameProperty);
			FirstMacro->Name = TEXT("Leg");
			FirstMacro->PostEditChangeProperty(Event);
			TestEqual(TEXT("First macro's name put back"), FirstMacro->Name.ToString(), FString(TEXT("Arm")));
		});

		It(TEXT("trims names, as the property editor does"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Trim"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			TestEqual(TEXT("Added trimmed"), Scripting->AddMacro(Library, TEXT(" Leg ")).Name, FString(TEXT("Leg")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:MacroName] Another macro of this library is named Arm."));
			TestTrue(TEXT("Padded duplicate refused"), Scripting->AddMacro(Library, TEXT(" Arm ")).Name.IsEmpty());
		});

		It(TEXT("adds, edits and removes variables, unique per direction"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Variables"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			const FCustomizableObjectScriptingMacroVariableInfo Input = Scripting->AddMacroVariable(Library, TEXT("Arm"), TEXT("Mesh"), TEXT("Input"), TEXT("Mesh"));
			TestEqual(TEXT("Input added"), Input.Name, FString(TEXT("Mesh")));
			TestEqual(TEXT("Pin type in the editor's case"), Input.PinType.ToString(), FString(TEXT("mesh")));
			TestEqual(TEXT("Output with the same name added"), Scripting->AddMacroVariable(Library, TEXT("Arm"), TEXT("Mesh"), TEXT("Output"), TEXT("mesh")).Direction, FString(TEXT("Output")));
			TestEqual(TEXT("Inputs node pin"), GetIONodePinNames(Library, TEXT("Arm"), ECOMacroIOType::COMVT_Input), TArray<FString>({ TEXT("Mesh") }));
			TestEqual(TEXT("Outputs node pin"), GetIONodePinNames(Library, TEXT("Arm"), ECOMacroIOType::COMVT_Output), TArray<FString>({ TEXT("Mesh") }));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:VariableName] Another input of this macro is named"));
			Scripting->AddMacroVariable(Library, TEXT("Arm"), TEXT("mesh"), TEXT("Input"), TEXT("mesh"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:PinType] A macro variable cannot have the pin type"));
			Scripting->AddMacroVariable(Library, TEXT("Arm"), TEXT("Other"), TEXT("Input"), TEXT("NoSuchType"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Direction] A new variable needs a Direction"));
			Scripting->AddMacroVariable(Library, TEXT("Arm"), TEXT("Other"), TEXT(""), TEXT("mesh"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Direction] Macro 'Arm' has an input and an output named 'Mesh'"));
			Scripting->RemoveMacroVariable(Library, TEXT("Arm"), TEXT("Mesh"));

			Scripting->SetMacroVariableProperties(Library, TEXT("Arm"), TEXT("Mesh"), { { TEXT("Name"), TEXT("Body") }, { TEXT("PinType"), TEXT("float") } }, TEXT("Input"));
			const FCustomizableObjectScriptingMacroLibraryInfo Info = Scripting->GetMacroLibraryInfo(Library);
			if (TestEqual(TEXT("One macro"), Info.Macros.Num(), 1) && TestEqual(TEXT("One input"), Info.Macros[0].Inputs.Num(), 1))
			{
				TestEqual(TEXT("Input renamed"), Info.Macros[0].Inputs[0].Name, FString(TEXT("Body")));
				TestEqual(TEXT("Input retyped"), Info.Macros[0].Inputs[0].PinType.ToString(), FString(TEXT("float")));
			}

			TestEqual(TEXT("Inputs node pin renamed"), GetIONodePinNames(Library, TEXT("Arm"), ECOMacroIOType::COMVT_Input), TArray<FString>({ TEXT("Body") }));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Macro variables have no setting"));
			Scripting->SetMacroVariableProperties(Library, TEXT("Arm"), TEXT("Body"), { { TEXT("Color"), TEXT("Red") } });

			Scripting->RemoveMacroVariable(Library, TEXT("Arm"), TEXT("Mesh"));
			TestTrue(TEXT("Output removed"), GetIONodePinNames(Library, TEXT("Arm"), ECOMacroIOType::COMVT_Output).IsEmpty());

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Output back"), GetIONodePinNames(Library, TEXT("Arm"), ECOMacroIOType::COMVT_Output), TArray<FString>({ TEXT("Mesh") }));

			AddExpectedErrorPlain(TEXT("[NotFound:VariableName] No variable 'Leg'"));
			Scripting->RemoveMacroVariable(Library, TEXT("Arm"), TEXT("Leg"));
		});

		It(TEXT("places a Macro Instance in an object by the macro's Name, and links its pins"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Instance"), TEXT("Tint"));
			UCustomizableObject* Object = CreateObject(TEXT("CO_MacroInstance"));
			if (!TestNotNull(TEXT("Library"), Library) || !TestNotNull(TEXT("Object"), Object))
			{
				return;
			}

			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Color"), TEXT("Input"), TEXT("color"));
			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Result"), TEXT("Output"), TEXT("color"));

			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeMacroInstance"),
				{ { TEXT("ParentMacroLibrary"), Library->GetPathName() }, { TEXT("ParentMacro"), TEXT("tint") } }, FVector2D::ZeroVector);
			const FCustomizableObjectScriptingPropertyInfo* ParentMacro = FindProperty(Node.Properties, TEXT("ParentMacro"));
			TestTrue(TEXT("ParentMacro read back as its Name"), ParentMacro && ParentMacro->Value == TEXT("Tint"));

			const FCustomizableObjectScriptingPinInfo* ColorPin = FindPin(Node, TEXT("Color"), TEXT("Input"));
			TestNotNull(TEXT("Output pin"), FindPin(Node, TEXT("Result"), TEXT("Output")));
			if (TestNotNull(TEXT("Input pin"), ColorPin))
			{
				const FCustomizableObjectScriptingNodeInfo Color = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D(-300.0, 0.0));
				const FCustomizableObjectScriptingPinInfo* ColorOutput = Color.Pins.FindByPredicate([](const FCustomizableObjectScriptingPinInfo& Pin) -> bool
				{
					return Pin.Direction == TEXT("Output");
				});
				if (TestNotNull(TEXT("Color output"), ColorOutput))
				{
					Scripting->AddLink(Object, ColorOutput->Path, ColorPin->Path);
					TestEqual(TEXT("Linked"), Scripting->GetGraphInfo(Object).Links.Num(), 1);
				}
			}

			TestEqual(TEXT("Its info's value set back"), Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("ParentMacro"), TEXT("Tint") } }).Name, Node.Name);

			// The instance is out of date once its macro's variables change, until it is refreshed
			UEdGraph* Source = Object->GetPrivate()->GetSource();
			UCustomizableObjectNodeMacroInstance* Instance = FindObject<UCustomizableObjectNodeMacroInstance>(Source, Node.Name);
			if (!TestNotNull(TEXT("Instance node"), Instance))
			{
				return;
			}

			auto HasInstanceInput = [this, Object, &Node](const FString& PinName) -> bool
			{
				const FCustomizableObjectScriptingNodeInfo NodeInfo = Scripting->GetNodeInfo(Object, Node.Name);
				return FindPin(NodeInfo, PinName, TEXT("Input")) != nullptr;
			};

			TestFalse(TEXT("Up to date"), Instance->IsNodeOutDatedAndNeedsRefresh());

			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Strength"), TEXT("Input"), TEXT("float"));
			TestTrue(TEXT("Out of date after a new variable"), Instance->IsNodeOutDatedAndNeedsRefresh());
			Instance->ReconstructNode();
			TestTrue(TEXT("New variable's pin once refreshed"), HasInstanceInput(TEXT("Strength")));
			TestFalse(TEXT("Up to date once refreshed"), Instance->IsNodeOutDatedAndNeedsRefresh());

			Scripting->SetMacroVariableProperties(Library, TEXT("Tint"), TEXT("Color"), { { TEXT("Name"), TEXT("Base") } });
			TestTrue(TEXT("Out of date after a rename"), Instance->IsNodeOutDatedAndNeedsRefresh());
			Instance->ReconstructNode();
			TestTrue(TEXT("Renamed variable's pin once refreshed"), HasInstanceInput(TEXT("Base")));
			TestEqual(TEXT("Its link kept, matched by variable"), Scripting->GetGraphInfo(Object).Links.Num(), 1);

			Scripting->RemoveMacroVariable(Library, TEXT("Tint"), TEXT("Base"));
			TestEqual(TEXT("A removed variable's links removed from the instance"), Scripting->GetGraphInfo(Object).Links.Num(), 0);

			AddExpectedErrorPlain(TEXT("[NotFound:Properties] No macro 'NoSuchMacro'"));
			Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("ParentMacro"), TEXT("NoSuchMacro") } });

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] ParentMacro takes the Name of a macro of the node's Macro Library, not a path"));
			Scripting->SetNodeProperties(Object, Node.Name, { { TEXT("ParentMacro"), Library->GetPathName() + TEXT(":NewMacro_0") } });

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] ParentMacro 'Tint' is the Name of a macro of a Macro Library"));
			Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeMacroInstance"), { { TEXT("ParentMacro"), TEXT("Tint") } }, FVector2D::ZeroVector);

			// The instance is out of date once its macro is removed, also when a reload leaves it without the macro. A warning it
			// already has for changed variables is replaced.
			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Extra"), TEXT("Input"), TEXT("float"));
			Instance->SetRefreshNodeWarning();
			Scripting->RemoveMacro(Library, TEXT("Tint"));
			TestTrue(TEXT("Out of date once its macro is removed"), Instance->IsNodeOutDatedAndNeedsRefresh());
			TestTrue(TEXT("Its message says the macro was removed"), Instance->GetRefreshMessage().Contains(TEXT("was removed")));
			TestTrue(TEXT("Its warning replaced"), Instance->ErrorMsg.Contains(TEXT("was removed")));
			Instance->ParentMacro = nullptr;
			TestTrue(TEXT("Still out of date without the macro, with its variables' pins"), Instance->IsNodeOutDatedAndNeedsRefresh());
		});

		It(TEXT("edits a macro's graph with the graph functions"), [this]() -> void
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Graph"), TEXT("Tint"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Color"), TEXT("Input"), TEXT("color"));
			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Result"), TEXT("Output"), TEXT("color"));
			UCustomizableObjectMacro* Macro = Scripting->GetMacro(Library, TEXT("Tint"));
			if (!TestNotNull(TEXT("Macro"), Macro))
			{
				return;
			}


			// The Inputs and Outputs nodes, whose pins are the variables
			const FCustomizableObjectScriptingGraphInfo Graph = Scripting->GetGraphInfo(Macro);
			TestEqual(TEXT("Inputs and Outputs nodes"), Graph.Nodes.Num(), 2);
			FString ColorPath;
			FString ResultPath;
			for (const FCustomizableObjectScriptingNodeInfo& Node : Graph.Nodes)
			{
				TestFalse(TEXT("Inputs and Outputs nodes cannot be removed"), Node.bCanDelete);
				for (const FCustomizableObjectScriptingPinInfo& Pin : Node.Pins)
				{
					if (Pin.Path.EndsWith(TEXT(".Color")) && Pin.Direction == TEXT("Output"))
					{
						ColorPath = Pin.Path;
					}
					else if (Pin.Path.EndsWith(TEXT(".Result")) && Pin.Direction == TEXT("Input"))
					{
						ResultPath = Pin.Path;
					}
				}
			}

			if (TestFalse(TEXT("Color pin of the Inputs node"), ColorPath.IsEmpty()) && TestFalse(TEXT("Result pin of the Outputs node"), ResultPath.IsEmpty()))
			{
				Scripting->AddLink(Macro, ColorPath, ResultPath);
				TestEqual(TEXT("Linked"), Scripting->GetGraphInfo(Macro).Links.Num(), 1);

				TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
				TestEqual(TEXT("Link undone"), Scripting->GetGraphInfo(Macro).Links.Num(), 0);
			}

			TestFalse(TEXT("Node added"), Scripting->AddNode(Macro, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D::ZeroVector).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] A 'UCustomizableObjectNodeObject' node cannot be added to this graph."));
			TestTrue(TEXT("Object node refused in a macro"), Scripting->AddNode(Macro, TEXT("UCustomizableObjectNodeObject"), {}, FVector2D::ZeroVector).Name.IsEmpty());

			AddExpectedErrorPlain(TEXT("[NotFound:MacroName] No macro 'NoSuchMacro'"));
			TestNull(TEXT("Unknown macro"), Scripting->GetMacro(Library, TEXT("NoSuchMacro")));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:ObjectOrMacro] No Customizable Object or macro provided."));
			Scripting->GetGraphInfo(nullptr);

			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				AddExpectedErrorPlain(TEXT("[ReadOnly:ObjectOrMacro] Asset '"));
				TestTrue(TEXT("Not added in a read-only library"), Scripting->AddNode(Macro, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D::ZeroVector).Name.IsEmpty());
			}

			Scripting->RemoveMacro(Library, TEXT("Tint"));
			AddExpectedErrorPlain(TEXT("[NotFound:ObjectOrMacro] Macro 'Tint' is not in its Macro Library: it was removed."));
			TestTrue(TEXT("Removed macro's graph not read"), Scripting->GetGraphInfo(Macro).Nodes.IsEmpty());
		});

		It(TEXT("does not let scripts turn a macro's Inputs node into an Outputs node"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Tunnel"), TEXT("Tint"));
			UCustomizableObjectMacro* Macro = Scripting->GetMacro(Library, TEXT("Tint"));
			if (!TestNotNull(TEXT("Macro"), Macro))
			{
				return;
			}

			const UCustomizableObjectNodeTunnel* InputNode = Macro->GetIONode(ECOMacroIOType::COMVT_Input);
			if (!TestNotNull(TEXT("Inputs node"), InputNode))
			{
				return;
			}

			AddExpectedErrorPlain(TEXT("[NotFound:Properties]"));
			Scripting->SetNodeProperties(Macro, InputNode->GetName(), { { TEXT("bIsInputNode"), TEXT("False") } });
			TestTrue(TEXT("Still the Inputs node"), InputNode->bIsInputNode);
		});

		It(TEXT("does not let a macro use itself"), [this]() -> void
		{
			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Recursion"), TEXT("Tint"));
			Scripting->AddMacro(Library, TEXT("Other"));
			UCustomizableObjectMacro* Macro = Scripting->GetMacro(Library, TEXT("Tint"));
			if (!TestNotNull(TEXT("Macro"), Macro))
			{
				return;
			}

			const FString LibraryPath = Library->GetPathName();
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Properties] Macro 'Tint' cannot use itself"));
			TestTrue(TEXT("Itself refused"), Scripting->AddNode(Macro, TEXT("UCustomizableObjectNodeMacroInstance"),
				{ { TEXT("ParentMacroLibrary"), LibraryPath }, { TEXT("ParentMacro"), TEXT("Tint") } }, FVector2D::ZeroVector).Name.IsEmpty());
			TestFalse(TEXT("Another macro of the library used"), Scripting->AddNode(Macro, TEXT("UCustomizableObjectNodeMacroInstance"),
				{ { TEXT("ParentMacroLibrary"), LibraryPath }, { TEXT("ParentMacro"), TEXT("Other") } }, FVector2D::ZeroVector).Name.IsEmpty());
		});

		It(TEXT("does not list the macros of a hidden library when a ParentMacro is not found"), [this]() -> void
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("Hidden/ML_Hidden"), TEXT("Tint"));
			UCustomizableObject* Object = CreateObject(TEXT("CO_HiddenMacro"));
			if (!TestNotNull(TEXT("Library"), Library) || !TestNotNull(TEXT("Object"), Object))
			{
				return;
			}

			const FString LibraryPath = Library->GetPathName();
			FScopedHiddenFolder Hidden(Folder / TEXT("Hidden"));
			AddExpectedErrorPlain(TEXT("[NotFound:Properties] No asset at '"));
			TestTrue(TEXT("Not added"), Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeMacroInstance"),
				{ { TEXT("ParentMacroLibrary"), LibraryPath }, { TEXT("ParentMacro"), TEXT("NoSuchMacro") } }, FVector2D::ZeroVector).Name.IsEmpty());
		});

		It(TEXT("does not remove a variable linked in an object the user cannot write to"), [this]() -> void
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_ReadOnlyInstance"), TEXT("Tint"));
			UCustomizableObject* Object = CreateObject(TEXT("ReadOnly/CO_ReadOnlyInstance"));
			if (!TestNotNull(TEXT("Library"), Library) || !TestNotNull(TEXT("Object"), Object))
			{
				return;
			}

			Scripting->AddMacroVariable(Library, TEXT("Tint"), TEXT("Color"), TEXT("Input"), TEXT("color"));
			const FCustomizableObjectScriptingNodeInfo Node = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeMacroInstance"),
				{ { TEXT("ParentMacroLibrary"), Library->GetPathName() }, { TEXT("ParentMacro"), TEXT("Tint") } }, FVector2D::ZeroVector);
			const FCustomizableObjectScriptingNodeInfo Color = Scripting->AddNode(Object, TEXT("UCustomizableObjectNodeColorConstant"), {}, FVector2D(-300.0, 0.0));
			const FCustomizableObjectScriptingPinInfo* ColorPin = FindPin(Node, TEXT("Color"), TEXT("Input"));
			const FCustomizableObjectScriptingPinInfo* ColorOutput = Color.Pins.FindByPredicate([](const FCustomizableObjectScriptingPinInfo& Pin) -> bool
			{
				return Pin.Direction == TEXT("Output");
			});
			if (!TestNotNull(TEXT("Instance pin"), ColorPin) || !TestNotNull(TEXT("Color output"), ColorOutput))
			{
				return;
			}

			Scripting->AddLink(Object, ColorOutput->Path, ColorPin->Path);

			FScopedReadOnlyFolder ReadOnly(Folder / TEXT("ReadOnly"));
			AddExpectedErrorPlain(TEXT("[ReadOnly:VariableName] Asset '"));
			Scripting->RemoveMacroVariable(Library, TEXT("Tint"), TEXT("Color"));
			TestEqual(TEXT("Variable kept"), Scripting->GetMacroLibraryInfo(Library).Macros[0].Inputs.Num(), 1);
			TestEqual(TEXT("Link kept"), Scripting->GetGraphInfo(Object).Links.Num(), 1);
		});

		It(TEXT("reads but does not edit libraries in folders the user cannot write to, and does not find hidden ones"), [this]() -> void
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObjectMacroLibrary* Library = CreateLibrary(TEXT("ML_Permissions"), TEXT("Arm"));
			if (!TestNotNull(TEXT("Library"), Library))
			{
				return;
			}

			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				TestEqual(TEXT("Read"), Scripting->GetMacroLibraryInfo(Library).Macros.Num(), 1);

				AddExpectedErrorPlain(TEXT("[ReadOnly:MacroLibrary] Asset '"));
				TestTrue(TEXT("Macro not added"), Scripting->AddMacro(Library, TEXT("Leg")).Name.IsEmpty());
			}

			{
				FScopedHiddenFolder Hidden(Folder);
				AddExpectedErrorPlain(TEXT("[NotFound:MacroLibrary]"));
				TestTrue(TEXT("Not read"), Scripting->GetMacroLibraryInfo(Library).Macros.IsEmpty());
			}
		});
	});

	Describe(TEXT("Instances"), [this]()
	{
		It(TEXT("creates an instance asset of an object, which need not be compiled"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_Instanced"));
			const UCustomizableObjectInstance* Instance = CreateInstance(Object, TEXT("COI_Plain"));
			if (!TestNotNull(TEXT("Instance"), Instance))
			{
				return;
			}

			TestEqual(TEXT("Package"), GetPackageName(Instance), Folder / TEXT("COI_Plain"));
			TestTrue(TEXT("Asset"), Instance->IsAsset());
			TestTrue(TEXT("Object"), Instance->GetCustomizableObject() == Object);

			const FCustomizableObjectScriptingInstanceInfo Info = Scripting->GetCustomizableObjectInstanceInfo(const_cast<UCustomizableObjectInstance*>(Instance));
			TestTrue(TEXT("Info object"), Info.Object == Object);
			TestTrue(TEXT("No parameters before compiling"), Info.Parameters.IsEmpty());
		});

		It(TEXT("makes a unique name only when asked"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_UniqueInstance"));
			const UCustomizableObjectInstance* First = CreateInstance(Object, TEXT("COI_Unique"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"));
			TestNull(TEXT("Taken name refused"), Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_Unique"), Object));

			UCustomizableObjectInstance* Second = Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_Unique"), Object, /*bMakeUniqueName*/ true);
			ObjectsToDelete.Add(Second);
			TestTrue(TEXT("Second instance next to the first"), First && Second && GetPackageName(First) != GetPackageName(Second));
		});

		It(TEXT("raises without an object, in a read-only folder, or for an object the reference policy refuses"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Object = CreateObject(TEXT("CO_PolicyTarget"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Object] No Customizable Object provided."));
			TestNull(TEXT("No object"), Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_NoObject"), nullptr));

			// The instance asset could not be saved referencing it
			UCustomizableObject* Transient = NewObject<UCustomizableObject>(GetTransientPackage());
			ObjectsToDelete.Add(Transient);
			AddExpectedErrorPlain(TEXT("is transient: instance '"));
			TestNull(TEXT("Transient object"), Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_TransientObject"), Transient));

			{
				FScopedRefusingReferencePolicy Policy(TEXT("CO_PolicyTarget"));
				AddExpectedErrorPlain(TEXT("refused by the project's asset reference policy"));
				TestNull(TEXT("Refused object"), Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_Refused"), Object));
			}

			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath]"));
				TestNull(TEXT("Read-only folder"), Scripting->CreateCustomizableObjectInstance(Folder / TEXT("COI_ReadOnly"), Object));
			}
		});

		It(TEXT("deletes an instance, and refuses to delete its object while the instance references it"), [this]()
		{
			UCustomizableObject* Object = CreateObject(TEXT("CO_ReferencedByInstance"));
			const UCustomizableObjectInstance* Instance = CreateInstance(Object, TEXT("COI_Delete"));
			const FString ObjectPath = Object->GetPathName();
			const FString InstancePath = Instance->GetPathName();

			AddExpectedErrorPlain(TEXT("' is still referenced by: ") + GetPackageName(Instance));
			Scripting->DeleteCustomizableObject(GetPackageName(Object));
			TestNotNull(TEXT("Object kept"), FindObject<UCustomizableObject>(nullptr, *ObjectPath));

			AddExpectedErrorPlain(TEXT("not a Customizable Object instance"));
			Scripting->DeleteCustomizableObjectInstance(GetPackageName(Object));

			Scripting->DeleteCustomizableObjectInstance(GetPackageName(Instance));
			TestNull(TEXT("Instance deleted"), FindObject<UCustomizableObjectInstance>(nullptr, *InstancePath));
		});

		It(TEXT("makes an instance an instance of another object, as one undo step"), [this]()
		{
			// Compiled: undo updates the instance, which would otherwise start compiling its object after the test
			UCustomizableObject* First = CreateCompiledObject(TEXT("CO_First"));
			UCustomizableObject* Second = CreateCompiledObject(TEXT("CO_Second"));
			UCustomizableObjectInstance* Instance = First && Second ? CreateInstance(First, TEXT("COI_Retarget")) : nullptr;
			if (!Instance)
			{
				return;
			}

			Scripting->SetInstanceCustomizableObject(Instance, Second);
			TestTrue(TEXT("Second object"), Instance->GetCustomizableObject() == Second);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestTrue(TEXT("First object after undo"), Instance->GetCustomizableObject() == First);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Object]"));
			Scripting->SetInstanceCustomizableObject(Instance, nullptr);
			TestTrue(TEXT("Object kept"), Instance->GetCustomizableObject() == First);
		});
	});

	Describe(TEXT("InstanceParameters"), [this]()
	{
		It(TEXT("lists the parameters of an instance with their values, and sets them as one undo step"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_InstanceParameters"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Parameters")) : nullptr;
			if (!Instance)
			{
				return;
			}

			FCustomizableObjectScriptingInstanceInfo Info = Scripting->GetCustomizableObjectInstanceInfo(Instance);
			TestEqual(TEXT("Current state"), Info.CurrentState, FString(TEXT("Default")));
			const FCustomizableObjectScriptingInstanceParameterInfo* Parameter = FindInstanceParameter(Info, TEXT("Body Mesh"));
			if (!TestNotNull(TEXT("Body Mesh parameter"), Parameter))
			{
				return;
			}

			TestEqual(TEXT("Value"), Parameter->Value, FString(SkeletalCubeMesh));
			const FCustomizableObjectScriptingObjectInfo ObjectInfo = Scripting->GetCustomizableObjectInfo(Object);
			const FCustomizableObjectScriptingParameterInfo* ObjectParameter = ObjectInfo.Parameters.FindByPredicate(
				[](const FCustomizableObjectScriptingParameterInfo& Candidate) { return Candidate.Name == TEXT("Body Mesh"); });
			TestTrue(TEXT("Object parameter type and default value"), ObjectParameter && ObjectParameter->Type == TEXT("SkeletalMesh")
				&& ObjectParameter->DefaultValue == SkeletalCubeMesh);
			TestTrue(TEXT("Getter"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));

			// Null clears the value
			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			TestTrue(TEXT("Cleared: a null value"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));
			Info = Scripting->GetCustomizableObjectInstanceInfo(Instance);
			Parameter = FindInstanceParameter(Info, TEXT("Body Mesh"));
			TestTrue(TEXT("Cleared value"), Parameter && Parameter->Value == TEXT("None"));

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestTrue(TEXT("Value after undo"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
		});

		It(TEXT("resets parameters to their defaults"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_InstanceReset"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Reset")) : nullptr;
			if (!Instance)
			{
				return;
			}

			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			Scripting->ResetInstanceParameters(Instance, { TEXT("Body Mesh") });
			TestTrue(TEXT("One reset"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));

			// A parameter without a value is ignored, as by the instance
			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			Scripting->ResetInstanceParameters(Instance, { TEXT("Body Mesh"), TEXT("Missing") });
			TestTrue(TEXT("Reset with a missing parameter"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));

			Scripting->ResetInstanceParameters(Instance, {});
			TestTrue(TEXT("All reset"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
		});

		It(TEXT("randomizes the parameters of an instance by seed, and resets an enum parameter to its object's default"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObjectWithEnum(TEXT("CO_InstanceRandom"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Random")) : nullptr;
			if (!Instance)
			{
				return;
			}

			const FCustomizableObjectScriptingObjectInfo ObjectInfo = Scripting->GetCustomizableObjectInfo(Object);
			const FCustomizableObjectScriptingParameterInfo* Outfit = ObjectInfo.Parameters.FindByPredicate(
				[](const FCustomizableObjectScriptingParameterInfo& Parameter) { return Parameter.Name == TEXT("Outfit"); });
			if (!Outfit)
			{
				AddError(TEXT("Outfit enum parameter not found"));
				return;
			}

			if (!TestTrue(TEXT("Outfit enum parameter"), Outfit->Type == TEXT("Enum") && Outfit->EnumValues == TArray<FString>{ TEXT("Hat"), TEXT("Cape"), TEXT("Boots") }))
			{
				return;
			}

			// The node's default is its first value
			TestEqual(TEXT("Default"), Outfit->DefaultValue, FString(TEXT("Hat")));
			Scripting->SetEnumParameter(Instance, TEXT("Outfit"), TEXT("Boots"));
			TestEqual(TEXT("Set"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Boots")));
			Scripting->ResetInstanceParameters(Instance, { TEXT("Outfit") });
			TestEqual(TEXT("Reset to the default"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Hat")));

			// The option is kept as given, as by the instance: an update uses the default for an unknown one
			Scripting->SetEnumParameter(Instance, TEXT("Outfit"), TEXT("Bogus"));
			TestEqual(TEXT("Unknown option kept"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Bogus")));

			// The same seed gives the same value; seeds give several values
			TSet<FString> Values;
			for (int32 Seed = 1; Seed <= 10; ++Seed)
			{
				Scripting->RandomizeInstanceParameters(Instance, Seed);
				const FString Value = Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString());
				Scripting->RandomizeInstanceParameters(Instance, Seed);
				TestEqual(FString::Printf(TEXT("Seed %d gives the same value"), Seed), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), Value);
				Values.Add(Value);
			}

			TestTrue(TEXT("Seeds give several values"), Values.Num() > 1);
		});

		It(TEXT("sets the state of an instance"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_InstanceState"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_State")) : nullptr;
			if (!Instance)
			{
				return;
			}

			Scripting->SetInstanceState(Instance, TEXT("Mesh Selection"));
			TestEqual(TEXT("State"), Scripting->GetCustomizableObjectInstanceInfo(Instance).CurrentState, FString(TEXT("Mesh Selection")));

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("State after undo"), Instance->GetCurrentState(), FString(TEXT("Default")));
		});

		It(TEXT("sets a parameter the object does not have as given, and raises without an instance"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_InstanceErrors"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Errors")) : nullptr;
			if (!Instance)
			{
				return;
			}

			// As by the instance: an update ignores it
			Scripting->SetFloatParameter(Instance, TEXT("Missing"), 1.0f);
			TestEqual(TEXT("Missing parameter set"), Scripting->GetFloatParameter(Instance, TEXT("Missing")).Get(0.0f), 1.0f);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Instance] No Customizable Object instance provided."));
			Scripting->SetColorParameter(nullptr, TEXT("Body Mesh"), FLinearColor::Red);

			TestTrue(TEXT("Value unchanged"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
		});

		It(TEXT("raises reading a parameter the instance has no value of, or of another type, rather than return an empty value"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_UnknownParameter"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_UnknownParameter")) : nullptr;
			UCustomizableObjectInstance* UncompiledInstance = CreateInstance(CreateUncompiledObject(TEXT("CO_UnknownParameterUncompiled")), TEXT("COI_UnknownParameterUncompiled"));
			if (!Instance || !UncompiledInstance)
			{
				return;
			}

			AddExpectedErrorPlain(TEXT("[NotFound:ParameterName] The instance has no Float parameter 'Typo'. Float parameters: (none)"));
			TestFalse(TEXT("Unknown parameter"), Scripting->GetFloatParameter(Instance, TEXT("Typo")).IsSet());

			AddExpectedErrorPlain(TEXT("[NotFound:ParameterName] 'Body Mesh' is a SkeletalMesh parameter, not a Float one."));
			TestFalse(TEXT("Parameter of another type"), Scripting->GetFloatParameter(Instance, TEXT("Body Mesh")).IsSet());

			AddExpectedErrorPlain(TEXT("[NotFound:ParameterName] The instance has no SkeletalMesh parameter 'Body Mesh': its object is not compiled, and the instance did not set it."));
			TestFalse(TEXT("Parameter not set before compiling"), Scripting->GetSkeletalMeshParameter(UncompiledInstance, TEXT("Body Mesh")).IsSet());

			// A value set for a parameter the object does not have is read back
			Scripting->SetFloatParameter(Instance, TEXT("Typo"), 0.5f);
			TestEqual(TEXT("Parameter set"), Scripting->GetFloatParameter(Instance, TEXT("Typo")).Get(0.0f), 0.5f);
		});

		It(TEXT("sets and reads the values of an instance before its object is compiled"), [this]()
		{
			UCustomizableObject* Object = CreateUncompiledObject(TEXT("CO_UncompiledValues"));
			UCustomizableObjectInstance* Instance = CreateInstance(Object, TEXT("COI_UncompiledValues"));
			if (!TestNotNull(TEXT("Instance"), Instance) || !TestFalse(TEXT("Not compiled"), Object->IsCompiled()))
			{
				return;
			}

			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			Scripting->SetFloatParameter(Instance, TEXT("Height"), 0.75f);
			Scripting->SetEnumParameter(Instance, TEXT("Outfit"), TEXT("Bogus"));
			Scripting->SetInstanceState(Instance, TEXT("Mesh Selection"));
			TestTrue(TEXT("Mesh read"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));
			TestEqual(TEXT("Float read"), Scripting->GetFloatParameter(Instance, TEXT("Height")).Get(0.0f), 0.75f);

			// The info lists the values set
			FCustomizableObjectScriptingInstanceInfo Info = Scripting->GetCustomizableObjectInstanceInfo(Instance);
			TestEqual(TEXT("State set"), Info.CurrentState, FString(TEXT("Mesh Selection")));
			TArray<FString> Names;
			Algo::Transform(Info.Parameters, Names, [](const FCustomizableObjectScriptingInstanceParameterInfo& Parameter) { return Parameter.Name; });
			TestEqual(TEXT("Values set, by name"), Names, TArray<FString>{ TEXT("Body Mesh"), TEXT("Height"), TEXT("Outfit") });
			const FCustomizableObjectScriptingInstanceParameterInfo* Height = FindInstanceParameter(Info, TEXT("Height"));
			TestTrue(TEXT("Height value"), Height && Height->Value == TEXT("0.75"));

			// Random values need the compiled parameters
			Scripting->ResetInstanceParameters(Instance, { TEXT("Outfit") });
			AddExpectedErrorPlain(TEXT("is not compiled: its parameters, which random values are drawn for, are unknown."));
			Scripting->RandomizeInstanceParameters(Instance, 1);

			// Once compiled, the editor drops the values of parameters the object does not have
			if (!CompileNow(Object))
			{
				return;
			}

			TestTrue(TEXT("Value kept after compiling"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));
			Info = Scripting->GetCustomizableObjectInstanceInfo(Instance);
			const FCustomizableObjectScriptingInstanceParameterInfo* BodyMesh = FindInstanceParameter(Info, TEXT("Body Mesh"));
			TestTrue(TEXT("Compiled parameters listed"), Info.Parameters.Num() == 1 && BodyMesh && BodyMesh->Value == TEXT("None"));
		});

		It(TEXT("refuses to edit a read-only instance, or to reference a value the reference policy refuses"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_InstancePermissions"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Permissions")) : nullptr;
			if (!Instance)
			{
				return;
			}

			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				AddExpectedErrorPlain(TEXT("[ReadOnly:Instance]"));
				Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
				TestTrue(TEXT("Read-only instance can be read"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
			}

			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			{
				FScopedRefusingReferencePolicy Policy(TEXT("SkeletalCube"));
				AddExpectedErrorPlain(TEXT("[InvalidArgument:Value]"));
				Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), LoadSkeletalCube());
				TestTrue(TEXT("Refused value not set"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));
			}
		});
	});

	Describe(TEXT("InstanceUpdate"), [this]()
	{
		It(TEXT("raises without an instance, and completes the result with the error"), [this]()
		{
			AddExpectedErrorPlain(TEXT("[InvalidArgument:Instance] No Customizable Object instance provided."));
			const UCustomizableObjectScriptingInstanceUpdateAsyncResult* Result = Scripting->UpdateCustomizableObjectInstance(nullptr);
			TestTrue(TEXT("Completed with the error, without an instance"), Result && Result->bIsComplete && !Result->Error.IsEmpty());
		});

		LatentIt(TEXT("compiles the object of an instance before updating it"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateUncompiledObject(TEXT("CO_UpdateUncompiled"));
			UCustomizableObjectInstance* Instance = CreateInstance(Object, TEXT("COI_UpdateUncompiled"));
			const UCustomizableObjectSystem* System = UCustomizableObjectSystem::GetInstance();
			if (!TestNotNull(TEXT("Instance"), Instance) || !TestNotNull(TEXT("System"), System))
			{
				Done.Execute();
				return;
			}

			// The automatic compilation of updates is an editor setting: disabled, the update fails
			const bool bAutoCompile = System->IsAutoCompileEnabled();
			WaitForResult<UCustomizableObjectScriptingInstanceUpdateAsyncResult>(Scripting->UpdateCustomizableObjectInstance(Instance), Done,
				[this, bAutoCompile, WeakObject = TWeakObjectPtr<UCustomizableObject>(Object)](const UCustomizableObjectScriptingInstanceUpdateAsyncResult& Result)
			{
				TestTrue(TEXT("No error"), Result.Error.IsEmpty());
				TestTrue(TEXT("Result"), Result.Value.Result == (bAutoCompile ? EUpdateResult::Success : EUpdateResult::Error));
				TestEqual(TEXT("Compiled"), WeakObject.IsValid() && WeakObject->IsCompiled(), bAutoCompile);
			});
		});

		LatentIt(TEXT("updates an instance again after a queued update of it failed, its object being no longer compiled"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Compiled = CreateCompiledObject(TEXT("CO_QueuedCompiled"));
			UCustomizableObject* Uncompiled = CreateObject(TEXT("CO_QueuedUncompiled"));
			UCustomizableObjectInstance* Instance = Compiled ? CreateInstance(Compiled, TEXT("COI_Queued")) : nullptr;
			if (!Instance)
			{
				Done.Execute();
				return;
			}

			// Queued, then failing when it starts: the instance's object is no longer compiled by then. The update left the instance
			// flagged as pending, which dropped its later updates
			Scripting->UpdateCustomizableObjectInstance(Instance);

			// As the instance's SetObject, changing the object does not cancel the queued update
			Scripting->SetInstanceCustomizableObject(Instance, Uncompiled);
			TestTrue(TEXT("Object changed while updating"), Instance->GetCustomizableObject() == Uncompiled);

			Tickers.Add(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[this, WeakInstance = TWeakObjectPtr<UCustomizableObjectInstance>(Instance), WeakCompiled = TWeakObjectPtr<UCustomizableObject>(Compiled), Ticks = 0,
				Update = TStrongObjectPtr<UCustomizableObjectScriptingInstanceUpdateAsyncResult>(), Done](float) mutable
			{
				if (!WeakInstance.IsValid() || !WeakCompiled.IsValid())
				{
					AddError(TEXT("Instance or object destroyed while updating"));
					Done.Execute();
					return false;
				}

				// Back to the compiled object once the queued update ran, failing: that starts another update. Before that, a new
				// update would replace the queued one instead. If the failed update left the instance flagged as pending, this
				// waits until the test times out
				if (Ticks == 0) //-V547
				{
					const UCustomizableObjectSystem* System = UCustomizableObjectSystem::GetInstance();
					if (WeakInstance->GetPrivate()->HasCOInstanceFlags(HasPendingHighPriorityUpdate | HasPendingLowPriorityUpdate)
						|| (System && System->IsUpdating(WeakInstance.Get())))
					{
						return true;
					}

					Ticks = 1;
					Scripting->SetInstanceCustomizableObject(WeakInstance.Get(), WeakCompiled.Get());
					Update.Reset(Scripting->UpdateCustomizableObjectInstance(WeakInstance.Get()));
					return true;
				}

				if (!Update || !Update->bIsComplete)
				{
					return Update.IsValid();
				}

				TestTrue(TEXT("No error"), Update->Error.IsEmpty());
				TestTrue(TEXT("Succeeded"), Update->Value.Result == EUpdateResult::Success);
				Done.Execute();
				return false;
			})));
		});

		LatentIt(TEXT("updates an instance in the background, completing with its result, the components it generated and the relevant parameters"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_Update"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Update")) : nullptr;
			if (!Instance)
			{
				Done.Execute();
				return;
			}

			UCustomizableObjectScriptingInstanceUpdateAsyncResult* AsyncResult = Scripting->UpdateCustomizableObjectInstance(Instance);
			TestTrue(TEXT("Returns before the update ends"), AsyncResult && !AsyncResult->bIsComplete);
			WaitForResult<UCustomizableObjectScriptingInstanceUpdateAsyncResult>(AsyncResult, Done, [this](const UCustomizableObjectScriptingInstanceUpdateAsyncResult& Result)
			{
				TestTrue(TEXT("No error"), Result.Error.IsEmpty());
				TestTrue(TEXT("Succeeded"), Result.Value.Result == EUpdateResult::Success);
				if (TestEqual(TEXT("Generated components"), Result.Value.Components.Num(), 1))
				{
					TestNotNull(TEXT("Generated mesh"), Result.Value.Components[0].SkeletalMesh.Get());
				}

				TestEqual(TEXT("Relevant parameters"), Result.Value.RelevantParameters, TArray<FString>{ TEXT("Body Mesh") });
			});
		});

		LatentIt(TEXT("completes an update with nothing to regenerate with what the instance generated"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_UpdateAgain"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_UpdateAgain")) : nullptr;
			if (!Instance)
			{
				Done.Execute();
				return;
			}

			// The second update has the same parameters as the first: Mutable does not run it (ErrorOptimized)
			Scripting->UpdateCustomizableObjectInstance(Instance);
			Tickers.Add(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[this, WeakInstance = TWeakObjectPtr<UCustomizableObjectInstance>(Instance), Second = TStrongObjectPtr<UCustomizableObjectScriptingInstanceUpdateAsyncResult>(), Done](float) mutable
			{
				if (!WeakInstance.IsValid())
				{
					AddError(TEXT("Instance destroyed while updating"));
					Done.Execute();
					return false;
				}

				if (!Second)
				{
					if (WeakInstance->GetPrivate()->SkeletalMeshStatus == ESkeletalMeshStatus::NotGenerated)
					{
						return true;
					}

					Second.Reset(Scripting->UpdateCustomizableObjectInstance(WeakInstance.Get()));
					return Second.IsValid();
				}

				if (!Second->bIsComplete)
				{
					return true;
				}

				TestTrue(TEXT("No error"), Second->Error.IsEmpty());
				TestTrue(TEXT("Succeeded"), Second->Value.Result == EUpdateResult::Success);
				TestEqual(TEXT("Generated components"), Second->Value.Components.Num(), 1);
				Done.Execute();
				return false;
			})));
		});

		LatentIt(TEXT("applies what an updated instance generated to a skeletal mesh component"), FTimespan::FromSeconds(120), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_Apply"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Apply")) : nullptr;
			if (!Instance)
			{
				Done.Execute();
				return;
			}

			// Before an update the instance generated no component: refused, rather than clearing the component
			USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetTransientPackage());
			AddExpectedErrorPlain(TEXT("[NotFound:ComponentName]"));
			TestFalse(TEXT("Not updated yet"), Scripting->ApplyInstanceToSkeletalMeshComponent(Instance, TEXT("Body"), Component));

			WaitForResult<UCustomizableObjectScriptingInstanceUpdateAsyncResult>(Scripting->UpdateCustomizableObjectInstance(Instance), Done,
				[this, WeakInstance = TWeakObjectPtr<UCustomizableObjectInstance>(Instance), StrongComponent = TStrongObjectPtr<USkeletalMeshComponent>(Component)](const UCustomizableObjectScriptingInstanceUpdateAsyncResult& Result)
			{
				if (!TestEqual(TEXT("Generated components"), Result.Value.Components.Num(), 1) || !TestTrue(TEXT("Instance"), WeakInstance.IsValid()))
				{
					return;
				}

				const FCustomizableObjectScriptingInstanceComponentInfo& Generated = Result.Value.Components[0];
				TestTrue(TEXT("Applied"), Scripting->ApplyInstanceToSkeletalMeshComponent(WeakInstance.Get(), Generated.Name, StrongComponent.Get()));
				TestTrue(TEXT("Generated mesh set"), StrongComponent->GetSkeletalMeshAsset() == Generated.SkeletalMesh.Get());
				TestFalse(TEXT("Applying again changes nothing"), Scripting->ApplyInstanceToSkeletalMeshComponent(WeakInstance.Get(), Generated.Name, StrongComponent.Get()));

				AddExpectedErrorPlain(TEXT("[NotFound:ComponentName]"));
				TestFalse(TEXT("Unknown component"), Scripting->ApplyInstanceToSkeletalMeshComponent(WeakInstance.Get(), TEXT("Missing"), StrongComponent.Get()));
				TestTrue(TEXT("Unknown component leaves the mesh"), StrongComponent->GetSkeletalMeshAsset() == Generated.SkeletalMesh.Get());

				AddExpectedErrorPlain(TEXT("[InvalidArgument:Component]"));
				TestFalse(TEXT("No component"), Scripting->ApplyInstanceToSkeletalMeshComponent(WeakInstance.Get(), Generated.Name, nullptr));
			});
		});
	});
	Describe(TEXT("InstanceParameterText"), [this]()
	{
		It(TEXT("exports and imports all the parameters of an instance, as one undo step"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_ParameterText"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_ParameterText")) : nullptr;
			if (!Instance)
			{
				return;
			}

			// An export holds the values the instance set, without its object: none on a new instance, whose parameters are at their defaults
			const TOptional<FString> DefaultText = Scripting->ExportInstanceParameters(Instance);
			Scripting->SetSkeletalMeshParameter(Instance, TEXT("Body Mesh"), nullptr);
			const TOptional<FString> Text = Scripting->ExportInstanceParameters(Instance);
			if (!TestTrue(TEXT("Exported"), DefaultText.IsSet() && Text.IsSet() && Text->Contains(TEXT("Body Mesh"))))
			{
				return;
			}

			TestEqual(TEXT("Nothing set on a new instance"), *DefaultText, FString(TEXT("()")));
			TestFalse(TEXT("Object not exported"), Text->Contains(TEXT("CustomizableObject")));

			// The parameters the export does not list are reset to their defaults, and the state if it names none
			Scripting->SetInstanceState(Instance, TEXT("Mesh Selection"));
			Scripting->ImportInstanceParameters(Instance, *DefaultText);
			TestTrue(TEXT("Reset to the default"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
			TestEqual(TEXT("First state, which the text leaves out"), Instance->GetCurrentState(), FString(TEXT("Default")));

			Scripting->ImportInstanceParameters(Instance, *Text);
			TestTrue(TEXT("Imported"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));

			// The import gives the values their parameter Ids, which the export leaves out: the same values give the same text
			const FString TextAgain = Scripting->ExportInstanceParameters(Instance).Get(FString());
			TestEqual(TEXT("Import then export gives the same text"), TextAgain, *Text);
			TestFalse(TEXT("No parameter Ids exported"), TextAgain.Contains(TEXT("Id=")));

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestTrue(TEXT("Value before the import"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));
		});

		It(TEXT("exports the same values set in another order as the same text, in parameter name order"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_ParameterTextOrder"));
			UCustomizableObjectInstance* First = Object ? CreateInstance(Object, TEXT("COI_ParameterTextOrderA")) : nullptr;
			UCustomizableObjectInstance* Second = Object ? CreateInstance(Object, TEXT("COI_ParameterTextOrderB")) : nullptr;
			if (!First || !Second)
			{
				return;
			}

			Scripting->SetFloatParameter(First, TEXT("Width"), 0.5f);
			Scripting->SetFloatParameter(First, TEXT("Age"), 0.25f);
			Scripting->SetFloatParameter(Second, TEXT("Age"), 0.25f);
			Scripting->SetFloatParameter(Second, TEXT("Width"), 0.5f);
			const FString FirstText = Scripting->ExportInstanceParameters(First).Get(FString());
			const FString SecondText = Scripting->ExportInstanceParameters(Second).Get(FString());
			TestEqual(TEXT("Same values in another order, same text"), SecondText, FirstText);
			const int32 AgePosition = FirstText.Find(TEXT("\"Age\""));
			const int32 WidthPosition = FirstText.Find(TEXT("\"Width\""));
			TestTrue(TEXT("In parameter name order"), AgePosition != INDEX_NONE && AgePosition < WidthPosition);
		});

		It(TEXT("imports the parameters of an instance of another object by name, keeping the instance's object"), [this]()
		{
			// Both objects have Body Mesh, an enum parameter and the same two states; the target's enum, Outfit, is not the source's
			UCustomizableObject* SourceObject = CreateCompiledObjectWithEnum(TEXT("CO_TextSource"), TEXT("Hairstyle"));
			UCustomizableObject* TargetObject = CreateCompiledObjectWithEnum(TEXT("CO_TextTarget"));
			UCustomizableObjectInstance* Source = SourceObject ? CreateInstance(SourceObject, TEXT("COI_TextSource")) : nullptr;
			UCustomizableObjectInstance* Target = TargetObject ? CreateInstance(TargetObject, TEXT("COI_TextTarget")) : nullptr;
			if (!Source || !Target)
			{
				return;
			}

			Scripting->SetSkeletalMeshParameter(Source, TEXT("Body Mesh"), nullptr);
			Scripting->SetEnumParameter(Source, TEXT("Hairstyle"), TEXT("Boots"));
			Scripting->SetInstanceState(Source, TEXT("Mesh Selection"));

			// As the instance editor's "Copy All Parameters" copies them, naming the source's object, and as exported, without it
			const FString EditorText = Source->GetPrivate()->GetDescriptor().ToString();
			for (const FString& Text : { EditorText, Scripting->ExportInstanceParameters(Source).Get(FString()) })
			{
				Scripting->SetEnumParameter(Target, TEXT("Outfit"), TEXT("Cape"));
				Scripting->ImportInstanceParameters(Target, Text);
				TestTrue(TEXT("Object kept"), Target->GetCustomizableObject() == TargetObject);
				TestTrue(TEXT("Shared parameter set"), Scripting->GetSkeletalMeshParameter(Target, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(nullptr));
				TestEqual(TEXT("Own parameter the text does not list reset"), Scripting->GetEnumParameter(Target, TEXT("Outfit")).Get(FString()), FString(TEXT("Hat")));
				TestEqual(TEXT("State set"), Target->GetCurrentState(), FString(TEXT("Mesh Selection")));
				TestFalse(TEXT("Source's parameter dropped"), Scripting->ExportInstanceParameters(Target).Get(FString()).Contains(TEXT("Hairstyle")));
			}
		});

		It(TEXT("imports an unknown option as the default and a state as given, and resets what the text does not list"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObjectWithEnum(TEXT("CO_TextOptions"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_TextOptions")) : nullptr;
			if (!Instance)
			{
				return;
			}

			Scripting->SetEnumParameter(Instance, TEXT("Outfit"), TEXT("Cape"));
			Scripting->SetInstanceState(Instance, TEXT("Mesh Selection"));

			// The reload replaces an option the object does not have with its default, as when the editor loads the instance
			Scripting->ImportInstanceParameters(Instance, TEXT("(IntParameterValues=((\"Outfit\",(Value=\"Scarf\"))))"));
			TestEqual(TEXT("Unknown option as the default"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Hat")));

			// Also for an entry the reload matches by Id: copied before the parameter was renamed, with the parameter's Id
			FGuid OutfitId;
			if (const TSharedPtr<const UE::Mutable::Private::FModel> Model = Object->GetPrivate()->GetModel())
			{
				for (const UE::Mutable::Private::FParameterDesc& ParameterDesc : Model->GetProgram().Parameters)
				{
					OutfitId = ParameterDesc.Name == TEXT("Outfit") ? ParameterDesc.UID : OutfitId;
				}
			}

			if (TestTrue(TEXT("Outfit has an Id"), OutfitId.IsValid()))
			{
				Scripting->ImportInstanceParameters(Instance, FString::Printf(TEXT("(IntParameterValues=((\"OldOutfit\",(Value=\"Boots\",Id=%s))))"), *OutfitId.ToString()));
				TestEqual(TEXT("Renamed entry set"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Boots")));
			}

			// As SetInstanceState: an update only logs an unknown state
			Scripting->ImportInstanceParameters(Instance, TEXT("(State=(\"Flying\"))"));
			TestEqual(TEXT("State as given"), Instance->GetCurrentState(), FString(TEXT("Flying")));

			// The text is all the values: the state it leaves out is the first one
			Scripting->ImportInstanceParameters(Instance, TEXT("(IntParameterValues=((\"Outfit\",(Value=\"Boots\"))))"));
			TestEqual(TEXT("Option set"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Boots")));
			TestEqual(TEXT("State reset"), Instance->GetCurrentState(), FString(TEXT("Default")));
		});

		It(TEXT("imports the values as given before the object is compiled"), [this]()
		{
			UCustomizableObject* Object = CreateUncompiledObject(TEXT("CO_TextUncompiled"));
			UCustomizableObjectInstance* Instance = CreateInstance(Object, TEXT("COI_TextUncompiled"));
			if (!TestNotNull(TEXT("Instance"), Instance))
			{
				return;
			}

			// The options and states are unknown, and so are the other objects' parameters: all kept
			Scripting->ImportInstanceParameters(Instance, TEXT("(IntParameterValues=((\"Outfit\",(Value=\"Scarf\"))),State=(\"Flying\"))"));
			TestEqual(TEXT("Option kept"), Scripting->GetEnumParameter(Instance, TEXT("Outfit")).Get(FString()), FString(TEXT("Scarf")));
			TestEqual(TEXT("State kept"), Scripting->GetCustomizableObjectInstanceInfo(Instance).CurrentState, FString(TEXT("Flying")));
			TestTrue(TEXT("Object kept"), Instance->GetCustomizableObject() == Object);
		});

		It(TEXT("raises for text that is not instance parameters, and keeps the values"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_TextErrors"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_TextErrors")) : nullptr;
			if (!Instance)
			{
				return;
			}

			// Unreadable, not struct text, or members the descriptor does not have, which importing would skip
			for (const TCHAR* Text : { TEXT("(NotAParameter"), TEXT(""), TEXT("(R=1,G=0,B=0,A=1)"), TEXT("(IntParameters=())") })
			{
				AddExpectedErrorPlain(TEXT("[InvalidArgument:Parameters]"));
				Scripting->ImportInstanceParameters(Instance, Text);
			}
			TestTrue(TEXT("Value kept"), Scripting->GetSkeletalMeshParameter(Instance, TEXT("Body Mesh")) == TOptional<USkeletalMesh*>(LoadSkeletalCube()));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Instance] No Customizable Object instance provided."));
			TestFalse(TEXT("No export without an instance"), Scripting->ExportInstanceParameters(nullptr).IsSet());
		});

		It(TEXT("sets InstancedStruct and Primitive values as given, and raises for an empty one"), [this]()
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_StructParameters"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_StructParameters")) : nullptr;
			if (!Instance)
			{
				return;
			}

			// As by the instance: an update ignores a value of another type, or of no parameter
			Scripting->SetInstancedStructParameter(Instance, TEXT("Clip"), FInstancedStruct::Make(FVector::OneVector));
			const TOptional<FInstancedStruct> Clip = Scripting->GetInstancedStructParameter(Instance, TEXT("Clip"));
			TestTrue(TEXT("Struct set"), Clip.IsSet() && Clip->GetPtr<FVector>() && *Clip->GetPtr<FVector>() == FVector::OneVector);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] No struct provided for parameter 'Clip'."));
			Scripting->SetInstancedStructParameter(Instance, TEXT("Clip"), FInstancedStruct());

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] No primitive provided for parameter 'Plane'."));
			Scripting->SetPrimitiveParameter(Instance, TEXT("Plane"), TInstancedStruct<FCustomizableObjectPrimitive>());
		});
	});

	Describe(TEXT("InstanceBake"), [this]()
	{
		It(TEXT("raises for an invalid or read-only folder, or an invalid base name, and completes the result with the error"), [this]()
		{
			using namespace UE::CustomizableObjectScripting::Tests;

			UCustomizableObjectInstance* Instance = CreateInstance(CreateObject(TEXT("CO_BakeErrors")), TEXT("COI_BakeErrors"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:OutputPath] Invalid folder 'NotAFolder'"));
			const UCustomizableObjectScriptingInstanceBakeAsyncResult* Result = Scripting->BakeCustomizableObjectInstance(Instance, TEXT("NotAFolder"));
			TestTrue(TEXT("Completed with the error"), Result && Result->bIsComplete && Result->Error.Contains(TEXT("Invalid folder 'NotAFolder'")));

			{
				FScopedReadOnlyFolder ReadOnly(Folder);
				AddExpectedErrorPlain(TEXT("[ReadOnly:OutputPath]"));
				Scripting->BakeCustomizableObjectInstance(Instance, Folder / TEXT("Baked"));
			}

			AddExpectedErrorPlain(TEXT("[InvalidArgument:BaseName] 'Hero:Body' has a character file names cannot have: ':'."));
			Scripting->BakeCustomizableObjectInstance(Instance, Folder / TEXT("Baked"), TEXT("Hero:Body"));

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Instance] No Customizable Object instance provided."));
			Scripting->BakeCustomizableObjectInstance(nullptr, Folder / TEXT("Baked"));
		});

		It(TEXT("raises for an instance of an object whose chain of parents loops, instead of crashing"), [this]()
		{
			// As the compile test: the base node's parent picker can make the loop, and compiling it for the bake crashed
			UCustomizableObject* Parent = CreateObject(TEXT("CO_BakeLoopParent"));
			Scripting->AddNode(Parent, TEXT("UCustomizableObjectNodeObjectGroup"), { { TEXT("GroupName"), TEXT("Body") } }, FVector2D::ZeroVector);
			UCustomizableObject* Child = Scripting->CreateCustomizableObject(Folder / TEXT("CO_BakeLoopChild"), Parent, TEXT("Body"), false);
			ObjectsToDelete.Add(Child);
			UCustomizableObjectNodeObject* ParentBase = GetRootNode(Parent);
			UCustomizableObjectInstance* Instance = CreateInstance(Parent, TEXT("COI_BakeLoop"));
			if (!TestNotNull(TEXT("Parent base node"), ParentBase) || !TestNotNull(TEXT("Child"), Child) || !TestNotNull(TEXT("Instance"), Instance))
			{
				return;
			}

			ParentBase->ParentObject = Child;
			Parent->GetPrivate()->SetIsChildObject(true);

			AddExpectedErrorPlain(TEXT("[InvalidArgument:Instance] Customizable Object '"));
			const UCustomizableObjectScriptingInstanceBakeAsyncResult* Result = Scripting->BakeCustomizableObjectInstance(Instance, Folder / TEXT("Baked"));
			TestTrue(TEXT("Completed with the error"), Result && Result->bIsComplete && !Result->Error.IsEmpty());

			ParentBase->ParentObject = nullptr;
			Parent->GetPrivate()->SetIsChildObject(false);
		});

		LatentIt(TEXT("bakes an instance in the background into saved assets, one instance at a time"), FTimespan::FromSeconds(300), [this](const FDoneDelegate& Done)
		{
			UCustomizableObject* Object = CreateCompiledObject(TEXT("CO_Bake"));
			UCustomizableObjectInstance* Instance = Object ? CreateInstance(Object, TEXT("COI_Bake")) : nullptr;
			if (!Instance)
			{
				Done.Execute();
				return;
			}

			const FString BakeFolder = Folder / TEXT("Baked");
			UCustomizableObjectScriptingInstanceBakeAsyncResult* AsyncResult = Scripting->BakeCustomizableObjectInstance(Instance, BakeFolder, TEXT("Test"));
			TestTrue(TEXT("Returns before the bake ends"), AsyncResult && !AsyncResult->bIsComplete);

			AddExpectedErrorPlain(TEXT("[OperationFailed:Instance] Instance '"));
			const UCustomizableObjectScriptingInstanceBakeAsyncResult* Second = Scripting->BakeCustomizableObjectInstance(Instance, BakeFolder, TEXT("Test"));
			TestTrue(TEXT("A second bake completes with the error"), Second && Second->bIsComplete && !Second->Error.IsEmpty());

			WaitForResult<UCustomizableObjectScriptingInstanceBakeAsyncResult>(AsyncResult, Done, [this, BakeFolder](const UCustomizableObjectScriptingInstanceBakeAsyncResult& Result)
			{
				TestTrue(TEXT("No error"), Result.Error.IsEmpty());
				TestTrue(TEXT("Succeeded"), Result.Value.bSucceeded);
				TestFalse(TEXT("Saved assets"), Result.Value.SavedAssets.IsEmpty());
				for (const FString& AssetPath : Result.Value.SavedAssets)
				{
					TestTrue(FString::Printf(TEXT("'%s' in the output folder"), *AssetPath), AssetPath.StartsWith(BakeFolder));

					// Deleted with the test's objects, from disk too
					ObjectsToDelete.Add(LoadObject<UObject>(nullptr, *(AssetPath + TEXT(".") + FPackageName::GetShortName(AssetPath))));
				}
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
