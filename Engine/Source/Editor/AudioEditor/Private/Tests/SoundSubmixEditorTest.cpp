// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "AudioAssetEditorSubsystem.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Factories/SoundSubmixFactory.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "Sound/SoundSubmix.h"
#include "SoundSubmixEditor.h"
#include "SoundSubmixGraph/SoundSubmixGraph.h"
#include "SoundSubmixGraph/SoundSubmixGraphNode.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtrTemplates.h"

BEGIN_DEFINE_SPEC(
	FSoundSubmixEditorSpec,
	TEXT("Audio.Editor.SoundSubmixEditor"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TArray<TWeakObjectPtr<USoundSubmix>> Created;
	USoundSubmix* Root = nullptr;
	USoundSubmix* FirstParent = nullptr;
	USoundSubmix* SecondParent = nullptr;
	USoundSubmix* Child = nullptr;
	FSoundSubmixEditor* Editor = nullptr;
	USoundSubmixGraph* Graph = nullptr;

	USoundSubmix* NewSubmix()
	{
		const FString Name = FString::Printf(TEXT("SM_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		USoundSubmix* Submix = Cast<USoundSubmix>(AssetTools.CreateAsset(Name, TEXT("/Game/SoundSubmixEditorSpec"), USoundSubmix::StaticClass(), NewObject<USoundSubmixFactory>()));
		Created.Add(Submix);
		return Submix;
	}

	static UAssetEditorSubsystem* GetAssetEditors()
	{
		return GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	}

	void SetParentFromScript(USoundSubmixBase* Submix, USoundSubmixBase* NewParent)
	{
		GEditor->GetEditorSubsystem<UAudioAssetEditorSubsystem>()->SetSubmixParent(Submix, NewParent);
	}

	// True when every node's links match its submix's children, which is what a hand edit relinks from.
	bool IsGraphCurrent() const
	{
		return Graph && !Graph->Nodes.ContainsByPredicate([](UEdGraphNode* Node)
		{
			USoundSubmixGraphNode* SubmixNode = CastChecked<USoundSubmixGraphNode>(Node);
			return SubmixNode->SoundSubmix && !SubmixNode->CheckRepresentsSoundSubmix();
		});
	}

	// The editor relinks on an editor tick after the change, so wait for it rather than for a fixed number of frames.
	void WhenGraphRelinked(TFunction<void()>&& Check)
	{
		TestFalse(TEXT("Graph is stale before the editor ticks"), IsGraphCurrent());
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Deadline, Check = MoveTemp(Check)](float)
		{
			if (!IsGraphCurrent() && FPlatformTime::Seconds() < Deadline)
			{
				return true;
			}
			TestTrue(TEXT("Graph relinked"), IsGraphCurrent());
			Check();
			return false;
		}));
	}

END_DEFINE_SPEC(FSoundSubmixEditorSpec)

void FSoundSubmixEditorSpec::Define()
{
	BeforeEach([this]()
	{
		Root = NewSubmix();
		FirstParent = NewSubmix();
		SecondParent = NewSubmix();
		Child = NewSubmix();
		FirstParent->SetParentSubmix(Root);
		SecondParent->SetParentSubmix(Root);
		Child->SetParentSubmix(FirstParent);

		Editor = nullptr;
		Graph = nullptr;
		if (GetAssetEditors()->OpenEditorForAsset(Root))
		{
			Editor = static_cast<FSoundSubmixEditor*>(GetAssetEditors()->FindEditorForAsset(Root, false));
			Graph = Editor ? Cast<USoundSubmixGraph>(Editor->GetGraph()) : nullptr;
		}
		TestNotNull(TEXT("Open graph"), Graph);
	});

	// Wait a tick after closing so the toolkit and any pending relink are gone before the submixes are deleted.
	LatentAfterEach([this](const FDoneDelegate& Done)
	{
		GetAssetEditors()->CloseAllEditorsForAsset(Root);
		Editor = nullptr;
		Graph = nullptr;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done](float)
		{
			// Disconnect first so no delete has a reference to fix up. The closed editor's graph still holds a node
			// for every submix it showed, including a detached one.
			TArray<UObject*> ToDelete;
			for (const TWeakObjectPtr<USoundSubmix>& Submix : Created)
			{
				if (Submix.IsValid())
				{
					Submix->SoundSubmixGraph = nullptr;
					Submix->SetParentSubmix(nullptr, false /* bModifyAssets */);
					ToDelete.Add(Submix.Get());
				}
			}
			ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
			Created.Reset();
			Done.Execute();
			return false;
		}));
	});

	LatentIt(TEXT("keeps a scripted move when the graph is edited by hand"), [this](const FDoneDelegate& Done)
	{
		SetParentFromScript(Child, SecondParent);
		WhenGraphRelinked([this, Done]()
		{
			Graph->LinkSoundSubmixes();
			TestEqual(TEXT("Parent"), Child->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(SecondParent));
			TestFalse(TEXT("Old parent lists the child"), FirstParent->ChildSubmixes.Contains(Child));
			TestTrue(TEXT("New parent lists the child"), SecondParent->ChildSubmixes.Contains(Child));
			Done.Execute();
		});
	});

	LatentIt(TEXT("keeps a scripted detach when the graph is edited by hand"), [this](const FDoneDelegate& Done)
	{
		SetParentFromScript(Child, nullptr);
		WhenGraphRelinked([this, Done]()
		{
			Graph->LinkSoundSubmixes();
			TestNull(TEXT("Parent"), Child->ParentSubmix.Get());
			TestFalse(TEXT("Old parent lists the child"), FirstParent->ChildSubmixes.Contains(Child));
			Done.Execute();
		});
	});

	LatentIt(TEXT("shows and edits a submix moved in from another tree"), [this](const FDoneDelegate& Done)
	{
		USoundSubmix* Outsider = NewSubmix();
		SetParentFromScript(Outsider, SecondParent);
		WhenGraphRelinked([this, Outsider, Done]()
		{
			TestNotNull(TEXT("Node"), Graph->FindExistingNode(Outsider));
			TestTrue(TEXT("Editing object"), GetAssetEditors()->FindEditorForAsset(Outsider, false) == static_cast<IAssetEditorInstance*>(Editor));
			Done.Execute();
		});
	});

	LatentIt(TEXT("relinks after undoing a scripted move"), [this](const FDoneDelegate& Done)
	{
		SetParentFromScript(Child, SecondParent);
		WhenGraphRelinked([this, Done]()
		{
			GEditor->UndoTransaction();
			TestTrue(TEXT("Graph relinked after undo"), IsGraphCurrent());
			Graph->LinkSoundSubmixes();
			TestEqual(TEXT("Parent"), Child->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(FirstParent));
			TestFalse(TEXT("Second parent lists the child"), SecondParent->ChildSubmixes.Contains(Child));
			Done.Execute();
		});
	});

	LatentIt(TEXT("leaves the root submix clean when relinking"), [this](const FDoneDelegate& Done)
	{
		Root->GetPackage()->SetDirtyFlag(false);
		SetParentFromScript(Child, SecondParent);
		WhenGraphRelinked([this, Done]()
		{
			TestFalse(TEXT("Root package dirty"), Root->GetPackage()->IsDirty());
			Done.Execute();
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
