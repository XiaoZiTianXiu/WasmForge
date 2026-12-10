// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Editor.h"
#include "EdGraphNode_Comment.h"
#include "Editor/TransBuffer.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "ObjectTools.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeLooping.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundNodeSwitch.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"
#include "SoundCueEditorSubsystem.h"
#include "SoundCueGraph/SoundCueGraphNode.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Audio::SoundCueEditorSubsystem::Tests
{
	// Stands in for UEFN's global class filter.
	class FRejectClassFilter : public IClassViewerFilter
	{
	public:
		explicit FRejectClassFilter(const UClass* InRejectedClass)
			: RejectedClass(InRejectedClass)
		{
		}

		virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			return InClass != RejectedClass;
		}

		virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			return true;
		}

	private:
		const UClass* RejectedClass = nullptr;
	};

	struct FScopedUndoBuffer
	{
		FScopedUndoBuffer()
			: OriginalBuffer(GEditor->Trans.Get())
			, TestBuffer(MakeBuffer())
			, BufferGuard(GEditor->Trans, TestBuffer.Get())
		{
		}

		static UTransBuffer* MakeBuffer()
		{
			UTransBuffer* Buffer = NewObject<UTransBuffer>(GetTransientPackage());
			Buffer->Initialize(1024 * 1024);
			return Buffer;
		}

		// Keeps the original undo buffer referenced while the guard swaps it out.
		TStrongObjectPtr<UTransactor> OriginalBuffer;
		TStrongObjectPtr<UTransBuffer> TestBuffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};
}

BEGIN_DEFINE_SPEC(
	FSoundCueEditorSubsystemSpec,
	TEXT("Audio.Editor.SoundCueEditorSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const TCHAR* TestFolder = TEXT("/Game/SoundCueEditorSubsystemSpec");
	const FName PermissionOwner = TEXT("SoundCueEditorSubsystemSpec");

	USoundCueEditorSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<USoundCue>> Created;
	bool bClassFilterInstalled = false;
	TSharedPtr<IClassViewerFilter> PreviousClassFilter;

	void RejectNodeClass(const UClass* NodeClass)
	{
		FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
		PreviousClassFilter = ClassViewerModule.GetGlobalClassViewerFilter();
		bClassFilterInstalled = true;
		ClassViewerModule.RegisterGlobalClassViewerFilter(MakeShared<UE::Audio::SoundCueEditorSubsystem::Tests::FRejectClassFilter>(NodeClass));
	}

	static IAssetTools& GetAssetTools()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	}

	static FString MakeAssetName()
	{
		return FString::Printf(TEXT("SC_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	}

	USoundCue* NewSoundCue()
	{
		USoundCue* SoundCue = Subsystem->CreateSoundCue(TestFolder, MakeAssetName());
		TestNotNull(TEXT("Created Sound Cue"), SoundCue);
		Created.Add(SoundCue);
		return SoundCue;
	}

	template<typename TNode>
	USoundNode* AddNode(USoundCue* SoundCue)
	{
		return Subsystem->AddNode(SoundCue, TNode::StaticClass());
	}

	static const FSoundCueNodeDescription* FindNode(const FSoundCueDescription& CueDescription, const USoundNode* Node)
	{
		return CueDescription.Nodes.FindByPredicate([Node](const FSoundCueNodeDescription& Entry) { return Entry.Node == Node; });
	}

	TArray<USoundNode*> GetChildren(USoundCue* SoundCue, const USoundNode* Node)
	{
		const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
		const FSoundCueNodeDescription* Entry = FindNode(CueDescription, Node);
		return Entry ? TArray<USoundNode*>(Entry->Children) : TArray<USoundNode*>();
	}

	static FIntPoint GetPosition(const FSoundCueDescription& CueDescription, const USoundNode* Node)
	{
		const FSoundCueNodeDescription* Entry = FindNode(CueDescription, Node);
		return Entry ? Entry->Position : FIntPoint::NoneValue;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	static FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

END_DEFINE_SPEC(FSoundCueEditorSubsystemSpec)

void FSoundCueEditorSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<USoundCueEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		GetAssetTools().GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		GetAssetTools().GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->UnregisterOwner(PermissionOwner);
		if (bClassFilterInstalled)
		{
			FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer").RegisterGlobalClassViewerFilter(
				PreviousClassFilter.IsValid() ? PreviousClassFilter.ToSharedRef() : MakeShared<UE::Audio::SoundCueEditorSubsystem::Tests::FRejectClassFilter>(nullptr));
			PreviousClassFilter.Reset();
			bClassFilterInstalled = false;
		}

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundCue>& SoundCue : Created)
		{
			if (SoundCue.IsValid())
			{
				ToDelete.Add(SoundCue.Get());
			}
		}
		ObjectTools::DeleteObjectsUnchecked(ToDelete);
		Created.Reset();
	});

	Describe(TEXT("CreateSoundCue"), [this]()
	{
		It(TEXT("creates an empty Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestNull(TEXT("Root"), CueDescription.Root.Get());
			TestEqual(TEXT("Node count"), CueDescription.Nodes.Num(), 0);
			TestTrue(TEXT("Asset names the Sound Cue"), CueDescription.Asset.Contains(SoundCue->GetName()));
		});

		It(TEXT("rejects an existing asset"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			ExpectRaise(TEXT("already exists"), [this, SoundCue]() { Subsystem->CreateSoundCue(TestFolder, SoundCue->GetName()); });
		});

		It(TEXT("rejects an invalid path or empty name"), [this]()
		{
			ExpectRaise(TEXT("not a valid asset path"), [this]() { Subsystem->CreateSoundCue(TEXT("NotAPath"), TEXT("SC_Bad")); });
			ExpectRaise(TEXT("must not be empty"), [this]() { Subsystem->CreateSoundCue(TestFolder, FString()); });
		});

		It(TEXT("rejects a folder that is not writable"), [this]()
		{
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);
			USoundCue* SoundCue = nullptr;
			ExpectRaise(TEXT("cannot create assets in"), [this, &SoundCue]() { SoundCue = Subsystem->CreateSoundCue(TestFolder, MakeAssetName()); });
			TestNull(TEXT("Created Sound Cue"), SoundCue);
		});
	});

	Describe(TEXT("GetSoundNodeClasses"), [this]()
	{
		It(TEXT("lists concrete node classes only"), [this]()
		{
			const TArray<UClass*> NodeClasses = Subsystem->GetSoundNodeClasses();
			TestTrue(TEXT("Wave Player"), NodeClasses.Contains(USoundNodeWavePlayer::StaticClass()));
			TestTrue(TEXT("Random"), NodeClasses.Contains(USoundNodeRandom::StaticClass()));
			TestFalse(TEXT("Abstract base class"), NodeClasses.Contains(USoundNode::StaticClass()));
		});
	});

	Describe(TEXT("AddNode"), [this]()
	{
		It(TEXT("adds unconnected nodes stacked in one column"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* First = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* Second = AddNode<USoundNodeWavePlayer>(SoundCue);
			TestTrue(TEXT("Node class"), Cast<USoundNodeWavePlayer>(First) && Cast<USoundNodeWavePlayer>(Second));
			TestEqual(TEXT("GetNodes"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ First, Second }));

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestEqual(TEXT("Same column"), GetPosition(CueDescription, Second).X, GetPosition(CueDescription, First).X);
			TestTrue(TEXT("Stacked downwards"), GetPosition(CueDescription, Second).Y > GetPosition(CueDescription, First).Y);
		});

		It(TEXT("rejects an abstract class or a null Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			ExpectRaise(TEXT("not a concrete USoundNode class"), [this, SoundCue]() { Subsystem->AddNode(SoundCue, USoundNode::StaticClass()); });
			ExpectRaise(TEXT("SoundCue must not be null"), [this]() { Subsystem->AddNode(nullptr, USoundNodeRandom::StaticClass()); });
			TestEqual(TEXT("Node count"), Subsystem->GetNodes(SoundCue).Num(), 0);
		});
	});

	Describe(TEXT("SetRootNode"), [this]()
	{
		It(TEXT("connects a node to the output"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->SetRootNode(SoundCue, Player);
			TestEqual(TEXT("Described root"), Subsystem->DescribeSoundCue(SoundCue).Root.Get(), Player);
			TestEqual(TEXT("First node"), SoundCue->FirstNode.Get(), Player);
		});

		It(TEXT("rejects a node from another Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Foreign = AddNode<USoundNodeWavePlayer>(NewSoundCue());
			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, Foreign]() { Subsystem->SetRootNode(SoundCue, Foreign); });
			TestNull(TEXT("First node"), SoundCue->FirstNode.Get());
		});
	});

	Describe(TEXT("ConnectNodes"), [this]()
	{
		It(TEXT("fills inputs in order and compiles the runtime children"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* First = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* Second = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->ConnectNodes(SoundCue, Random, First, 0);
			Subsystem->ConnectNodes(SoundCue, Random, Second, 1);
			TestEqual(TEXT("Described children"), GetChildren(SoundCue, Random), TArray<USoundNode*>({ First, Second }));
			TestEqual(TEXT("Runtime children"), TArray<USoundNode*>(Random->ChildNodes), TArray<USoundNode*>({ First, Second }));
		});

		It(TEXT("replaces an existing child"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Looping = AddNode<USoundNodeLooping>(SoundCue);
			USoundNode* First = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* Second = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->ConnectNodes(SoundCue, Looping, First, 0);
			Subsystem->ConnectNodes(SoundCue, Looping, Second, 0);
			TestEqual(TEXT("Children"), GetChildren(SoundCue, Looping), TArray<USoundNode*>({ Second }));
		});

		It(TEXT("rejects loops, self links, foreign nodes and inputs out of range"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Looping = AddNode<USoundNodeLooping>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* Foreign = AddNode<USoundNodeWavePlayer>(NewSoundCue());
			Subsystem->ConnectNodes(SoundCue, Random, Looping, 0);

			ExpectRaise(TEXT("would create a loop"), [this, SoundCue, Looping, Random]() { Subsystem->ConnectNodes(SoundCue, Looping, Random, 0); });
			ExpectRaise(TEXT("cannot be connected to itself"), [this, SoundCue, Random]() { Subsystem->ConnectNodes(SoundCue, Random, Random, 0); });
			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, Random, Foreign]() { Subsystem->ConnectNodes(SoundCue, Random, Foreign, 1); });
			ExpectRaise(TEXT("child index 1 is out of range"), [this, SoundCue, Looping, Player]() { Subsystem->ConnectNodes(SoundCue, Looping, Player, 1); });
			ExpectRaise(TEXT("child index 0 is out of range"), [this, SoundCue, Player, Looping]() { Subsystem->ConnectNodes(SoundCue, Player, Looping, 0); });
			ExpectRaise(TEXT("SoundCue must not be null"), [this]() { Subsystem->ConnectNodes(nullptr, nullptr, nullptr, 0); });
			TestEqual(TEXT("Children unchanged"), GetChildren(SoundCue, Random), TArray<USoundNode*>({ Looping, nullptr }));
		});
	});

	Describe(TEXT("DisconnectChild"), [this]()
	{
		It(TEXT("empties the input"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->ConnectNodes(SoundCue, Random, Player, 0);
			Subsystem->DisconnectChild(SoundCue, Random, 0);
			TestNull(TEXT("Child"), GetChildren(SoundCue, Random)[0]);
		});

		It(TEXT("rejects an empty or missing input"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			ExpectRaise(TEXT("is not connected"), [this, SoundCue, Random]() { Subsystem->DisconnectChild(SoundCue, Random, 0); });
			ExpectRaise(TEXT("has no input 99"), [this, SoundCue, Random]() { Subsystem->DisconnectChild(SoundCue, Random, 99); });
			ExpectRaise(TEXT("SoundCue must not be null"), [this]() { Subsystem->DisconnectChild(nullptr, nullptr, 0); });
		});
	});

	Describe(TEXT("RemoveNode"), [this]()
	{
		It(TEXT("removes the node and its connections"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->SetRootNode(SoundCue, Random);
			Subsystem->ConnectNodes(SoundCue, Random, Player, 0);

			Subsystem->RemoveNode(SoundCue, Player);
			TestEqual(TEXT("Nodes"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Random }));
			TestNull(TEXT("Child"), GetChildren(SoundCue, Random)[0]);

			Subsystem->RemoveNode(SoundCue, Random);
			TestNull(TEXT("Root"), Subsystem->DescribeSoundCue(SoundCue).Root.Get());
		});

		It(TEXT("rejects a removed or null node"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->RemoveNode(SoundCue, Player);
			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, Player]() { Subsystem->RemoveNode(SoundCue, Player); });
			ExpectRaise(TEXT("node must not be null"), [this, SoundCue]() { Subsystem->RemoveNode(SoundCue, nullptr); });
		});
	});

	Describe(TEXT("AddNodeInput and RemoveNodeInput"), [this]()
	{
		It(TEXT("add and remove inputs, shifting later connections down"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Switch = AddNode<USoundNodeSwitch>(SoundCue);
			TArray<USoundNode*> Players;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Players.Add(AddNode<USoundNodeWavePlayer>(SoundCue));
				Subsystem->ConnectNodes(SoundCue, Switch, Players.Last(), Index);
			}

			const int32 StartingInputs = GetChildren(SoundCue, Switch).Num();
			Subsystem->RemoveNodeInput(SoundCue, Switch, StartingInputs - 1);
			TArray<USoundNode*> Children = GetChildren(SoundCue, Switch);
			TestEqual(TEXT("Input count after removing the last"), Children.Num(), StartingInputs - 1);
			TestEqual(TEXT("Connections kept"), TArray<USoundNode*>(Children.GetData(), FMath::Min(Children.Num(), 3)), Players);

			Subsystem->RemoveNodeInput(SoundCue, Switch, 0);
			TestEqual(TEXT("Connections shifted down"), GetChildren(SoundCue, Switch), TArray<USoundNode*>({ Players[1], Players[2] }));

			Subsystem->AddNodeInput(SoundCue, Switch);
			Children = GetChildren(SoundCue, Switch);
			TestEqual(TEXT("Input count after adding"), Children.Num(), 3);
			TestNull(TEXT("New input"), Children.Last());
		});

		It(TEXT("respect the node's child limits"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Looping = AddNode<USoundNodeLooping>(SoundCue);
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Switch = AddNode<USoundNodeSwitch>(SoundCue);
			while (GetChildren(SoundCue, Switch).Num() > 1)
			{
				Subsystem->RemoveNodeInput(SoundCue, Switch, 0);
			}

			ExpectRaise(TEXT("maximum of 1 inputs"), [this, SoundCue, Looping]() { Subsystem->AddNodeInput(SoundCue, Looping); });
			ExpectRaise(TEXT("needs at least 1 inputs"), [this, SoundCue, Switch]() { Subsystem->RemoveNodeInput(SoundCue, Switch, 0); });
			ExpectRaise(TEXT("has no input 9"), [this, SoundCue, Random]() { Subsystem->RemoveNodeInput(SoundCue, Random, 9); });
			ExpectRaise(TEXT("node must not be null"), [this, SoundCue]() { Subsystem->AddNodeInput(SoundCue, nullptr); });
		});
	});

	Describe(TEXT("LayoutSoundCue"), [this]()
	{
		It(TEXT("lays the tree out right to left, inputs stacked in order"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Modulator = AddNode<USoundNodeModulator>(SoundCue);
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			TArray<USoundNode*> Players;
			for (int32 Index = 0; Index < 4; ++Index)
			{
				Players.Add(AddNode<USoundNodeWavePlayer>(SoundCue));
			}
			USoundNode* Unconnected = AddNode<USoundNodeLooping>(SoundCue);
			Subsystem->SetRootNode(SoundCue, Modulator);
			Subsystem->ConnectNodes(SoundCue, Modulator, Random, 0);
			for (int32 Index = 0; Index < Players.Num(); ++Index)
			{
				Subsystem->ConnectNodes(SoundCue, Random, Players[Index], Index);
			}

			Subsystem->LayoutSoundCue(SoundCue);

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			const FIntPoint ModulatorPosition = GetPosition(CueDescription, Modulator);
			const FIntPoint RandomPosition = GetPosition(CueDescription, Random);
			TestTrue(TEXT("Columns run right to left from the output"), GetPosition(CueDescription, Players[0]).X < RandomPosition.X && RandomPosition.X < ModulatorPosition.X && ModulatorPosition.X < 0);
			for (int32 Index = 1; Index < Players.Num(); ++Index)
			{
				TestEqual(TEXT("Inputs share a column"), GetPosition(CueDescription, Players[Index]).X, GetPosition(CueDescription, Players[0]).X);
				TestTrue(TEXT("Inputs stack downwards in input order"), GetPosition(CueDescription, Players[Index]).Y > GetPosition(CueDescription, Players[Index - 1]).Y);
			}
			TestTrue(TEXT("Parent centred on its inputs"), GetPosition(CueDescription, Players[0]).Y <= RandomPosition.Y && RandomPosition.Y <= GetPosition(CueDescription, Players.Last()).Y);
			TestTrue(TEXT("Unconnected nodes below the tree"), GetPosition(CueDescription, Unconnected).Y > GetPosition(CueDescription, Players.Last()).Y);
		});

		It(TEXT("lays out a disconnected subtree from its root, whatever order its nodes were added"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* Looping = AddNode<USoundNodeLooping>(SoundCue);
			Subsystem->ConnectNodes(SoundCue, Looping, Player, 0);

			Subsystem->LayoutSoundCue(SoundCue);

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestTrue(TEXT("Child left of its parent"), GetPosition(CueDescription, Player).X < GetPosition(CueDescription, Looping).X);
		});

		It(TEXT("rejects a null Sound Cue"), [this]()
		{
			ExpectRaise(TEXT("SoundCue must not be null"), [this]() { Subsystem->LayoutSoundCue(nullptr); });
		});
	});

	Describe(TEXT("DescribeSoundCue"), [this]()
	{
		It(TEXT("reports duration, node details and editable properties"), [this]()
		{
			USoundWave* SineWave = LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
			if (!TestNotNull(TEXT("Engine sine wave"), SineWave))
			{
				return;
			}

			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNodeWavePlayer* Player = Cast<USoundNodeWavePlayer>(AddNode<USoundNodeWavePlayer>(SoundCue));
			Subsystem->SetRootNode(SoundCue, Player);
			Player->SetSoundWave(SineWave);

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestTrue(TEXT("Duration follows the root's wave"), CueDescription.Duration > 0.0f);

			const FSoundCueNodeDescription* PlayerEntry = FindNode(CueDescription, Player);
			const FSoundCueNodeDescription* RandomEntry = FindNode(CueDescription, Random);
			if (!PlayerEntry || !RandomEntry)
			{
				AddError(TEXT("Every node described"));
				return;
			}
			const FString* Wave = PlayerEntry->Properties.Find(TEXT("SoundWaveAssetPtr"));
			TestTrue(TEXT("Property exported as text"), Wave && Wave->Contains(TEXT("1kSineTonePing")));
			TestEqual(TEXT("MinChildren"), RandomEntry->MinChildren, Random->GetMinChildNodes());
			TestEqual(TEXT("MaxChildren"), RandomEntry->MaxChildren, Random->GetMaxChildNodes());
			TestFalse(TEXT("Title"), RandomEntry->Title.IsEmpty());
			TestTrue(TEXT("Editable property listed"), RandomEntry->Properties.Contains(TEXT("bRandomizeWithoutReplacement")));
			TestFalse(TEXT("Non-editable property listed"), RandomEntry->Properties.Contains(TEXT("HasBeenUsed")));
		});

		It(TEXT("rejects a null Sound Cue"), [this]()
		{
			ExpectRaise(TEXT("DescribeSoundCue: SoundCue must not be null"), [this]() { Subsystem->DescribeSoundCue(nullptr); });
			ExpectRaise(TEXT("GetNodes: SoundCue must not be null"), [this]() { Subsystem->GetNodes(nullptr); });
		});
	});

	Describe(TEXT("SetNodePosition and SetNodeComment"), [this]()
	{
		It(TEXT("move a node and set its comment bubble, reported by DescribeSoundCue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(-713, 251));
			Subsystem->SetNodeComment(SoundCue, Player, TEXT("Footstep variation"));

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestEqual(TEXT("Position"), GetPosition(CueDescription, Player), FIntPoint(-713, 251));
			if (const FSoundCueNodeDescription* Entry = FindNode(CueDescription, Player); TestNotNull(TEXT("Entry"), Entry))
			{
				TestEqual(TEXT("Comment"), Entry->NodeComment, FString(TEXT("Footstep variation")));
				TestTrue(TEXT("Comment visible"), Entry->bCommentVisible);
			}
		});

		It(TEXT("hide a comment, and remove it with empty text"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			UEdGraphNode* GraphNode = Player->GetGraphNode();

			Subsystem->SetNodeComment(SoundCue, Player, TEXT("Hidden"), false);
			TestEqual(TEXT("Hidden comment kept"), GraphNode->NodeComment, FString(TEXT("Hidden")));
			TestFalse(TEXT("Hidden comment bubble"), static_cast<bool>(GraphNode->bCommentBubbleVisible));

			Subsystem->SetNodeComment(SoundCue, Player, TEXT("Shown"));
			Subsystem->SetNodeComment(SoundCue, Player, FString());
			TestTrue(TEXT("Comment removed"), GraphNode->NodeComment.IsEmpty());
			TestFalse(TEXT("Removed comment bubble"), static_cast<bool>(GraphNode->bCommentBubbleVisible));
		});

		It(TEXT("reject foreign or null nodes and out-of-range positions"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			USoundNode* ForeignNode = AddNode<USoundNodeWavePlayer>(NewSoundCue());
			const FIntPoint Before = GetPosition(Subsystem->DescribeSoundCue(SoundCue), Player);

			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, ForeignNode]() { Subsystem->SetNodePosition(SoundCue, ForeignNode, FIntPoint::ZeroValue); });
			ExpectRaise(TEXT("node must not be null"), [this, SoundCue]() { Subsystem->SetNodeComment(SoundCue, nullptr, TEXT("X")); });
			ExpectRaise(TEXT("position must lie within"), [this, SoundCue, Player]() { Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(0, TNumericLimits<int32>::Lowest())); });
			TestEqual(TEXT("Position unchanged"), GetPosition(Subsystem->DescribeSoundCue(SoundCue), Player), Before);
		});

		It(TEXT("accept positions up to a million units out and reject one more"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);

			Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(-1000000, 1000000));
			TestEqual(TEXT("Position at the limit"), GetPosition(Subsystem->DescribeSoundCue(SoundCue), Player), FIntPoint(-1000000, 1000000));
			ExpectRaise(TEXT("position must lie within"), [this, SoundCue, Player]() { Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(1000001, 0)); });
			ExpectRaise(TEXT("position must lie within"), [this, SoundCue, Player]() { Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(0, -1000001)); });
		});
	});

	Describe(TEXT("Comment boxes"), [this]()
	{
		It(TEXT("adds a box at a position and describes it"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			UEdGraphNode_Comment* Comment = Subsystem->AddCommentBox(SoundCue, TEXT("Footsteps"), FIntPoint(-500, -200), FIntPoint(300, 150));
			if (!TestNotNull(TEXT("Comment"), Comment))
			{
				return;
			}
			TestEqual(TEXT("Comment boxes"), Subsystem->GetCommentBoxes(SoundCue), TArray<UEdGraphNode_Comment*>({ Comment }));

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			if (TestEqual(TEXT("Described comments"), CueDescription.Comments.Num(), 1))
			{
				const FSoundCueCommentDescription& Described = CueDescription.Comments[0];
				TestEqual(TEXT("Comment"), Described.Comment.Get(), Comment);
				TestEqual(TEXT("Text"), Described.Text, FString(TEXT("Footsteps")));
				TestEqual(TEXT("Position"), Described.Position, FIntPoint(-500, -200));
				TestEqual(TEXT("Size"), Described.Size, FIntPoint(300, 150));
				TestTrue(TEXT("No nodes inside"), Described.Nodes.IsEmpty());
			}
		});

		It(TEXT("adds a box around nodes and lists them as inside it"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			Subsystem->LayoutSoundCue(SoundCue);
			UEdGraphNode_Comment* Comment = Subsystem->AddCommentBoxAroundNodes(SoundCue, TEXT("Variations"), { Random, Player });
			if (!TestNotNull(TEXT("Comment"), Comment))
			{
				return;
			}

			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			if (!TestEqual(TEXT("Described comments"), CueDescription.Comments.Num(), 1))
			{
				return;
			}
			const FSoundCueCommentDescription& Described = CueDescription.Comments[0];
			TestTrue(TEXT("Random inside"), Described.Nodes.Contains(Random));
			TestTrue(TEXT("Player inside"), Described.Nodes.Contains(Player));
			for (const USoundNode* Node : { Random, Player })
			{
				const FIntPoint Position = GetPosition(CueDescription, Node);
				TestTrue(TEXT("Box leaves a margin above and left of the node"), Described.Position.X < Position.X && Described.Position.Y < Position.Y);
			}
		});

		It(TEXT("renames, resizes, recolors and removes a box, keeping its nodes"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			UEdGraphNode_Comment* Comment = Subsystem->AddCommentBoxAroundNodes(SoundCue, TEXT("Before"), { Player });

			Subsystem->SetCommentBoxText(SoundCue, Comment, TEXT("After"));
			Subsystem->SetCommentBoxBounds(SoundCue, Comment, FIntPoint(10, 20), FIntPoint(30, 40));
			Subsystem->SetCommentBoxColor(SoundCue, Comment, FLinearColor::Red);
			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			if (!TestEqual(TEXT("Described comments"), CueDescription.Comments.Num(), 1))
			{
				return;
			}
			const FSoundCueCommentDescription& Described = CueDescription.Comments[0];
			TestEqual(TEXT("Text"), Described.Text, FString(TEXT("After")));
			TestEqual(TEXT("Position"), Described.Position, FIntPoint(10, 20));
			TestEqual(TEXT("Size"), Described.Size, FIntPoint(30, 40));
			TestEqual(TEXT("Color"), Described.Color, FLinearColor::Red);

			Subsystem->RemoveCommentBox(SoundCue, Comment);
			TestTrue(TEXT("No comment boxes"), Subsystem->GetCommentBoxes(SoundCue).IsEmpty());
			TestEqual(TEXT("Nodes kept"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Player }));
		});

		It(TEXT("lists a node that only partly overlaps the box"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			const FIntPoint NodePosition = GetPosition(Subsystem->DescribeSoundCue(SoundCue), Player);
			Subsystem->AddCommentBox(SoundCue, TEXT("Edge"), NodePosition + FIntPoint(20, 10), FIntPoint(200, 200));
			const FSoundCueDescription CueDescription = Subsystem->DescribeSoundCue(SoundCue);
			TestTrue(TEXT("Straddling node listed"), CueDescription.Comments.Num() == 1 && CueDescription.Comments[0].Nodes.Contains(Player));
		});

		It(TEXT("rejects bad sizes, empty or foreign nodes, and boxes from another Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundCue* OtherCue = NewSoundCue();
			USoundNode* ForeignNode = AddNode<USoundNodeWavePlayer>(OtherCue);
			UEdGraphNode_Comment* ForeignComment = Subsystem->AddCommentBox(OtherCue, TEXT("Other"), FIntPoint::ZeroValue, FIntPoint(100, 100));

			ExpectRaise(TEXT("AddCommentBox: SoundCue must not be null"), [this]() { Subsystem->AddCommentBox(nullptr, TEXT("X"), FIntPoint::ZeroValue, FIntPoint(100, 100)); });
			ExpectRaise(TEXT("size 0 x 100 must be positive"), [this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint::ZeroValue, FIntPoint(0, 100)); });
			ExpectRaise(TEXT("must lie within"), [this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint(MAX_int32 - 10, 0), FIntPoint(100, 100)); });
			ExpectRaise(TEXT("must lie within"), [this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint(MIN_int32, 0), FIntPoint(100, 100)); });
			ExpectRaise(TEXT("must lie within"), [this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint(0, MIN_int32), FIntPoint(100, 100)); });
			ExpectRaise(TEXT("must lie within"), [this, OtherCue, ForeignComment]() { Subsystem->SetCommentBoxBounds(OtherCue, ForeignComment, FIntPoint::ZeroValue, FIntPoint(MAX_int32, 100)); });
			ExpectRaise(TEXT("Nodes must not be empty"), [this, SoundCue]() { Subsystem->AddCommentBoxAroundNodes(SoundCue, TEXT("X"), {}); });
			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, ForeignNode]() { Subsystem->AddCommentBoxAroundNodes(SoundCue, TEXT("X"), { ForeignNode }); });
			ExpectRaise(TEXT("is not a comment box in"), [this, SoundCue, ForeignComment]() { Subsystem->SetCommentBoxText(SoundCue, ForeignComment, TEXT("X")); });
			ExpectRaise(TEXT("comment box must not be null"), [this, SoundCue]() { Subsystem->RemoveCommentBox(SoundCue, nullptr); });
			TestTrue(TEXT("Nothing added"), Subsystem->GetCommentBoxes(SoundCue).IsEmpty());
			TestEqual(TEXT("Other box untouched"), ForeignComment->NodeComment, FString(TEXT("Other")));
		});
	});

	Describe(TEXT("Asset permissions"), [this]()
	{
		It(TEXT("allow reading but not editing a read-only Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is read-only"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("AddNode raises"), CaptureErrors([this, SoundCue]() { Subsystem->AddNode(SoundCue, USoundNodeRandom::StaticClass()); }).Contains(TEXT("is read-only")));
			TestTrue(TEXT("SetRootNode raises"), CaptureErrors([this, SoundCue, Player]() { Subsystem->SetRootNode(SoundCue, Player); }).Contains(TEXT("is read-only")));
			TestEqual(TEXT("DescribeSoundCue raises"), CaptureErrors([this, SoundCue]() { Subsystem->DescribeSoundCue(SoundCue); }), FString());
			TestEqual(TEXT("Nodes"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Player }));
		});

		It(TEXT("allow listing but not editing comment boxes in a read-only Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			UEdGraphNode_Comment* Comment = Subsystem->AddCommentBox(SoundCue, TEXT("Note"), FIntPoint::ZeroValue, FIntPoint(100, 100));
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is read-only"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("AddCommentBox raises"), CaptureErrors([this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint::ZeroValue, FIntPoint(100, 100)); }).Contains(TEXT("is read-only")));
			TestTrue(TEXT("RemoveCommentBox raises"), CaptureErrors([this, SoundCue, Comment]() { Subsystem->RemoveCommentBox(SoundCue, Comment); }).Contains(TEXT("is read-only")));
			TestEqual(TEXT("Comment boxes"), Subsystem->GetCommentBoxes(SoundCue), TArray<UEdGraphNode_Comment*>({ Comment }));
		});

		It(TEXT("reject moving or commenting a node in a read-only Sound Cue"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is read-only"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("SetNodePosition raises"), CaptureErrors([this, SoundCue, Player]() { Subsystem->SetNodePosition(SoundCue, Player, FIntPoint(1, 2)); }).Contains(TEXT("is read-only")));
			TestTrue(TEXT("SetNodeComment raises"), CaptureErrors([this, SoundCue, Player]() { Subsystem->SetNodeComment(SoundCue, Player, TEXT("X")); }).Contains(TEXT("is read-only")));
			TestTrue(TEXT("No comment"), Player->GetGraphNode()->NodeComment.IsEmpty());
		});

		It(TEXT("reject a Sound Cue in a hidden folder"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			GetAssetTools().GetFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is not accessible"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
			TestTrue(TEXT("DescribeSoundCue raises"), CaptureErrors([this, SoundCue]() { Subsystem->DescribeSoundCue(SoundCue); }).Contains(TEXT("is not accessible")));
			TestTrue(TEXT("GetNodes raises"), CaptureErrors([this, SoundCue]() { Subsystem->GetNodes(SoundCue); }).Contains(TEXT("is not accessible")));
			TestTrue(TEXT("AddNode raises"), CaptureErrors([this, SoundCue]() { Subsystem->AddNode(SoundCue, USoundNodeRandom::StaticClass()); }).Contains(TEXT("is not accessible")));
		});

		It(TEXT("reject comment boxes in a hidden folder"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			GetAssetTools().GetFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is not accessible"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("GetCommentBoxes raises"), CaptureErrors([this, SoundCue]() { Subsystem->GetCommentBoxes(SoundCue); }).Contains(TEXT("is not accessible")));
			TestTrue(TEXT("AddCommentBox raises"), CaptureErrors([this, SoundCue]() { Subsystem->AddCommentBox(SoundCue, TEXT("X"), FIntPoint::ZeroValue, FIntPoint(100, 100)); }).Contains(TEXT("is not accessible")));
		});
	});

	Describe(TEXT("Project restrictions"), [this]()
	{
		It(TEXT("list and add only the node classes the project allows"), [this]()
		{
			RejectNodeClass(USoundNodeSwitch::StaticClass());
			const TArray<UClass*> NodeClasses = Subsystem->GetSoundNodeClasses();
			TestFalse(TEXT("Rejected class listed"), NodeClasses.Contains(USoundNodeSwitch::StaticClass()));
			TestTrue(TEXT("Allowed class listed"), NodeClasses.Contains(USoundNodeWavePlayer::StaticClass()));

			USoundCue* SoundCue = NewSoundCue();
			ExpectRaise(TEXT("is not allowed in this project's Sound Cues"), [this, SoundCue]() { Subsystem->AddNode(SoundCue, USoundNodeSwitch::StaticClass()); });
			TestNotNull(TEXT("Allowed node added"), AddNode<USoundNodeWavePlayer>(SoundCue));
			TestEqual(TEXT("Node count"), Subsystem->GetNodes(SoundCue).Num(), 1);
		});

		It(TEXT("reject creating a Sound Cue when the project does not allow the asset type"), [this]()
		{
			GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->AddDenyListItem(PermissionOwner, USoundCue::StaticClass()->GetClassPathName().ToString());
			USoundCue* SoundCue = nullptr;
			ExpectRaise(TEXT("does not allow creating SoundCue assets"), [this, &SoundCue]() { SoundCue = Subsystem->CreateSoundCue(TestFolder, MakeAssetName()); });
			TestNull(TEXT("Created Sound Cue"), SoundCue);
		});
	});

	Describe(TEXT("Undo"), [this]()
	{
		It(TEXT("undoes and redoes each edit as one step"), [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			UE::Audio::SoundCueEditorSubsystem::Tests::FScopedUndoBuffer UndoBuffer;

			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			TestTrue(TEXT("Undo AddNode"), GEditor->UndoTransaction());
			TestEqual(TEXT("AddNode undone"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Random }));
			TestTrue(TEXT("Redo AddNode"), GEditor->RedoTransaction());
			TestEqual(TEXT("AddNode redone"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Random, Player }));

			Subsystem->SetRootNode(SoundCue, Random);
			TestTrue(TEXT("Undo SetRootNode"), GEditor->UndoTransaction());
			TestNull(TEXT("SetRootNode undone"), SoundCue->FirstNode.Get());
			TestTrue(TEXT("Redo SetRootNode"), GEditor->RedoTransaction());
			TestEqual(TEXT("SetRootNode redone"), SoundCue->FirstNode.Get(), Random);

			Subsystem->ConnectNodes(SoundCue, Random, Player, 0);
			TestTrue(TEXT("Undo ConnectNodes"), GEditor->UndoTransaction());
			TestNull(TEXT("ConnectNodes undone"), GetChildren(SoundCue, Random)[0]);
			TestTrue(TEXT("Redo ConnectNodes"), GEditor->RedoTransaction());
			TestEqual(TEXT("ConnectNodes redone"), GetChildren(SoundCue, Random)[0], Player);

			Subsystem->RemoveNode(SoundCue, Player);
			TestTrue(TEXT("Undo RemoveNode"), GEditor->UndoTransaction());
			TestEqual(TEXT("RemoveNode undone"), GetChildren(SoundCue, Random)[0], Player);
			TestTrue(TEXT("Redo RemoveNode"), GEditor->RedoTransaction());
			TestEqual(TEXT("RemoveNode redone"), Subsystem->GetNodes(SoundCue), TArray<USoundNode*>({ Random }));
		});

		It(TEXT("undoes connecting past the existing inputs"), [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Random = AddNode<USoundNodeRandom>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			const USoundCueGraphNode* RandomGraphNode = Cast<USoundCueGraphNode>(Random->GetGraphNode());
			const int32 StartingInputs = RandomGraphNode->GetInputCount();
			UE::Audio::SoundCueEditorSubsystem::Tests::FScopedUndoBuffer UndoBuffer;

			Subsystem->ConnectNodes(SoundCue, Random, Player, StartingInputs + 1);
			TestEqual(TEXT("Inputs added"), RandomGraphNode->GetInputCount(), StartingInputs + 2);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Inputs after undo"), RandomGraphNode->GetInputCount(), StartingInputs);
			TestEqual(TEXT("Children after undo"), Random->ChildNodes.Num(), StartingInputs);

			TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
			TestEqual(TEXT("Inputs after redo"), RandomGraphNode->GetInputCount(), StartingInputs + 2);
			TestEqual(TEXT("Children after redo"), Random->ChildNodes.Num(), StartingInputs + 2);
			TestEqual(TEXT("Connected child after redo"), Random->ChildNodes.Last().Get(), Player);
		});

		It(TEXT("undoes and redoes comment box edits as one step each"), [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			UE::Audio::SoundCueEditorSubsystem::Tests::FScopedUndoBuffer UndoBuffer;

			UEdGraphNode_Comment* Comment = Subsystem->AddCommentBox(SoundCue, TEXT("Before"), FIntPoint::ZeroValue, FIntPoint(100, 100));
			TestTrue(TEXT("Undo AddCommentBox"), GEditor->UndoTransaction());
			TestTrue(TEXT("AddCommentBox undone"), Subsystem->GetCommentBoxes(SoundCue).IsEmpty());
			TestTrue(TEXT("Redo AddCommentBox"), GEditor->RedoTransaction());
			TestEqual(TEXT("AddCommentBox redone"), Subsystem->GetCommentBoxes(SoundCue), TArray<UEdGraphNode_Comment*>({ Comment }));

			Subsystem->SetCommentBoxText(SoundCue, Comment, TEXT("After"));
			TestTrue(TEXT("Undo SetCommentBoxText"), GEditor->UndoTransaction());
			TestEqual(TEXT("SetCommentBoxText undone"), Comment->NodeComment, FString(TEXT("Before")));

			Subsystem->SetCommentBoxBounds(SoundCue, Comment, FIntPoint(10, 20), FIntPoint(30, 40));
			TestTrue(TEXT("Undo SetCommentBoxBounds"), GEditor->UndoTransaction());
			TestEqual(TEXT("SetCommentBoxBounds undone"), FIntPoint(Comment->NodeWidth, Comment->NodeHeight), FIntPoint(100, 100));

			Subsystem->SetCommentBoxColor(SoundCue, Comment, FLinearColor::Red);
			TestTrue(TEXT("Undo SetCommentBoxColor"), GEditor->UndoTransaction());
			TestNotEqual(TEXT("SetCommentBoxColor undone"), Comment->CommentColor, FLinearColor::Red);

			Subsystem->RemoveCommentBox(SoundCue, Comment);
			TestTrue(TEXT("Undo RemoveCommentBox"), GEditor->UndoTransaction());
			TestEqual(TEXT("RemoveCommentBox undone"), Subsystem->GetCommentBoxes(SoundCue), TArray<UEdGraphNode_Comment*>({ Comment }));
			TestTrue(TEXT("Redo RemoveCommentBox"), GEditor->RedoTransaction());
			TestTrue(TEXT("RemoveCommentBox redone"), Subsystem->GetCommentBoxes(SoundCue).IsEmpty());
		});

		It(TEXT("undoes moving and commenting a node as one step each"), [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			UEdGraphNode* GraphNode = Player->GetGraphNode();
			const FIntPoint Before(GraphNode->NodePosX, GraphNode->NodePosY);
			UE::Audio::SoundCueEditorSubsystem::Tests::FScopedUndoBuffer UndoBuffer;

			Subsystem->SetNodePosition(SoundCue, Player, Before + FIntPoint(300, 300));
			TestTrue(TEXT("Undo SetNodePosition"), GEditor->UndoTransaction());
			TestEqual(TEXT("SetNodePosition undone"), FIntPoint(GraphNode->NodePosX, GraphNode->NodePosY), Before);

			Subsystem->SetNodeComment(SoundCue, Player, TEXT("Note"));
			TestTrue(TEXT("Undo SetNodeComment"), GEditor->UndoTransaction());
			TestTrue(TEXT("SetNodeComment undone"), GraphNode->NodeComment.IsEmpty() && !GraphNode->bCommentBubbleVisible);
			TestTrue(TEXT("Redo SetNodeComment"), GEditor->RedoTransaction());
			TestEqual(TEXT("SetNodeComment redone"), GraphNode->NodeComment, FString(TEXT("Note")));
		});

		It(TEXT("records nothing for a failed edit"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Looping = AddNode<USoundNodeLooping>(SoundCue);
			USoundNode* Player = AddNode<USoundNodeWavePlayer>(SoundCue);
			UE::Audio::SoundCueEditorSubsystem::Tests::FScopedUndoBuffer UndoBuffer;

			ExpectRaise(TEXT("child index 1 is out of range"), [this, SoundCue, Looping, Player]() { Subsystem->ConnectNodes(SoundCue, Looping, Player, 1); });
			TestEqual(TEXT("Undo entries"), UndoBuffer.TestBuffer->GetQueueLength(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
