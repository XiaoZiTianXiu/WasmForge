// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Factories/SoundClassFactory.h"
#include "Math/IntPoint.h"
#include "Misc/Guid.h"
#include "ObjectTools.h"
#include "Sound/SoundClass.h"
#include "SoundClassEditor.h"
#include "SoundClassGraph/SoundClassGraphNode.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FSoundClassEditorSpec,
	TEXT("Audio.Editor.SoundClassEditor"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TArray<TWeakObjectPtr<USoundClass>> Created;

	USoundClass* NewSoundClass()
	{
		const FString Name = FString::Printf(TEXT("SC_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		USoundClass* SoundClass = Cast<USoundClass>(AssetTools.CreateAsset(Name, TEXT("/Game/SoundClassEditorSpec"), USoundClass::StaticClass(), NewObject<USoundClassFactory>()));
		Created.Add(SoundClass);
		return SoundClass;
	}

	// The editor is registered against the top class of the tree it shows, not necessarily the class it was opened on.
	FSoundClassEditor* FindEditor(USoundClass* RootSoundClass)
	{
		IAssetEditorInstance* Editor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(RootSoundClass, false /* bFocusIfOpen */);
		return Editor && Editor->GetEditorName() == FName("SoundClassEditor") ? static_cast<FSoundClassEditor*>(Editor) : nullptr;
	}

	FSoundClassEditor* OpenEditor(USoundClass* SoundClass, USoundClass* RootSoundClass)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(SoundClass);
		return FindEditor(RootSoundClass);
	}

	// Matches what Python's set_editor_property does. The override is protected on USoundClass, so dispatch through UObject.
	void SetParentAsScriptWould(USoundClass* Child, USoundClass* NewParent)
	{
		Child->Modify();
		Child->SetParentClass(NewParent);
		FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, ParentClass)));
		static_cast<UObject*>(Child)->PostEditChangeProperty(ChangedEvent);
	}

	// Matches what Python's set_editor_property does for the whole child list.
	void SetChildClassesAsScriptWould(USoundClass* Parent, const TArray<USoundClass*>& NewChildClasses)
	{
		FProperty* ChildClassesProperty = FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, ChildClasses));
		static_cast<UObject*>(Parent)->PreEditChange(ChildClassesProperty);
		Parent->ChildClasses = NewChildClasses;
		FPropertyChangedEvent ChangedEvent(ChildClassesProperty);
		static_cast<UObject*>(Parent)->PostEditChangeProperty(ChangedEvent);
	}

	static const USoundClassGraphNode* FindNode(const USoundClass* GraphOwner, const USoundClass* SoundClass)
	{
		if (const UEdGraph* Graph = GraphOwner->SoundClassGraph)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const USoundClassGraphNode* ClassNode = Cast<USoundClassGraphNode>(Node);
				if (ClassNode && ClassNode->SoundClass == SoundClass)
				{
					return ClassNode;
				}
			}
		}
		return nullptr;
	}

	// Nodes are a row (100 units) apart when the graph lays them out.
	void ExpectChildrenLaidOut(const USoundClass* Parent, const TArray<USoundClass*>& Children)
	{
		const USoundClassGraphNode* ParentNode = FindNode(Parent, Parent);
		if (!TestNotNull(TEXT("Parent node"), ParentNode))
		{
			return;
		}

		TArray<int32> ChildRows;
		for (const USoundClass* Child : Children)
		{
			const USoundClassGraphNode* ChildNode = FindNode(Parent, Child);
			if (!TestNotNull(TEXT("Child node"), ChildNode))
			{
				return;
			}
			TestTrue(TEXT("Child is on the child side of its parent"), ChildNode->NodePosX > ParentNode->NodePosX);
			for (const int32 Row : ChildRows)
			{
				TestTrue(FString::Printf(TEXT("Child rows %d and %d are a row apart"), Row, ChildNode->NodePosY), FMath::Abs(ChildNode->NodePosY - Row) >= 100);
			}
			ChildRows.Add(ChildNode->NodePosY);
		}
	}

	// Every node's position relative to the graph owner's node, keyed by the class it shows.
	static TMap<const USoundClass*, FIntPoint> GetLayout(const USoundClass* GraphOwner)
	{
		TMap<const USoundClass*, FIntPoint> Layout;
		const USoundClassGraphNode* OwnerNode = FindNode(GraphOwner, GraphOwner);
		if (OwnerNode)
		{
			for (const UEdGraphNode* Node : GraphOwner->SoundClassGraph->Nodes)
			{
				if (const USoundClassGraphNode* ClassNode = Cast<USoundClassGraphNode>(Node))
				{
					Layout.Add(ClassNode->SoundClass, FIntPoint(ClassNode->NodePosX - OwnerNode->NodePosX, ClassNode->NodePosY - OwnerNode->NodePosY));
				}
			}
		}
		return Layout;
	}

	void ExpectNoOverlaps(const USoundClass* GraphOwner)
	{
		const TMap<const USoundClass*, FIntPoint> Layout = GetLayout(GraphOwner);
		for (const TPair<const USoundClass*, FIntPoint>& A : Layout)
		{
			for (const TPair<const USoundClass*, FIntPoint>& B : Layout)
			{
				if (A.Key != B.Key && A.Value.X == B.Value.X)
				{
					TestTrue(FString::Printf(TEXT("%s and %s are a row apart"), *A.Key->GetName(), *B.Key->GetName()), FMath::Abs(A.Value.Y - B.Value.Y) >= 100);
				}
			}
		}
	}

	// The editor re-roots on the tick after a change. Next-tick timers set in the same frame run in no set order,
	// so check a tick later.
	void AfterEditorRefresh(TFunction<void()>&& Check, const FDoneDelegate& Done)
	{
		GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateLambda([Check = MoveTemp(Check), Done]() mutable
		{
			GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateLambda([Check = MoveTemp(Check), Done]()
			{
				Check();
				Done.Execute();
			}));
		}));
	}

END_DEFINE_SPEC(FSoundClassEditorSpec)

void FSoundClassEditorSpec::Define()
{
	AfterEach([this]()
	{
		UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundClass>& SoundClass : Created)
		{
			if (SoundClass.IsValid())
			{
				AssetEditors->CloseAllEditorsForAsset(SoundClass.Get());
				SoundClass->SetParentClass(nullptr);
				SoundClass->ChildClasses.Reset();
				ToDelete.Add(SoundClass.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();
	});

	Describe(TEXT("DirtyState"), [this]()
	{
		LatentIt(TEXT("leaves classes with an open graph clean when unrelated classes get a parent"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Bystander = NewSoundClass();
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();

			// Opening the editor gives Bystander a graph, which every parent change then refreshes.
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Bystander);
			Bystander->GetPackage()->SetDirtyFlag(false);

			SetParentAsScriptWould(Child, Parent);

			// Check after the editor's own deferred root check too.
			AfterEditorRefresh([this, Bystander, Child]()
			{
				TestFalse(TEXT("Bystander is dirty"), Bystander->GetPackage()->IsDirty());
				TestTrue(TEXT("Child is dirty"), Child->GetPackage()->IsDirty());
			}, Done);
		});
	});

	Describe(TEXT("Delete"), [this]()
	{
		LatentIt(TEXT("deletes the edited class while an editor shows its parent's tree"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			SetParentAsScriptWould(Child, Parent);
			TestNotNull(TEXT("Editor"), OpenEditor(Child, Parent));

			// The editor is registered to Parent, but Parent's graph references Child, so the delete closes it.
			TestEqual(TEXT("Deleted"), ObjectTools::ForceDeleteObjects({ Child }, false /* bShowConfirmation */), 1);
			TestNull(TEXT("Editor after delete"), FindEditor(Parent));

			// The delete itself may have queued a root check; neither it nor a later edit may reach the closed editor.
			SetParentAsScriptWould(NewSoundClass(), Parent);
			AfterEditorRefresh([]() {}, Done);
		});
	});

	Describe(TEXT("Layout"), [this]()
	{
		LatentIt(TEXT("places children parented one at a time while the graph is open apart from each other"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			if (!TestNotNull(TEXT("Editor"), OpenEditor(Parent, Parent)))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(First, Parent);
			SetParentAsScriptWould(Second, Parent);
			AfterEditorRefresh([this, Parent, First, Second]()
			{
				ExpectChildrenLaidOut(Parent, { First, Second });
			}, Done);
		});

		LatentIt(TEXT("places children added in one edit while the graph is open apart from each other"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			if (!TestNotNull(TEXT("Editor"), OpenEditor(Parent, Parent)))
			{
				Done.Execute();
				return;
			}

			SetChildClassesAsScriptWould(Parent, { First, Second });
			AfterEditorRefresh([this, Parent, First, Second]()
			{
				ExpectChildrenLaidOut(Parent, { First, Second });
			}, Done);
		});

		LatentIt(TEXT("places a new child below the subtree of a child already shown"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* Shown = NewSoundClass();
			USoundClass* ShownChildA = NewSoundClass();
			USoundClass* ShownChildB = NewSoundClass();
			USoundClass* Added = NewSoundClass();
			SetParentAsScriptWould(Shown, Parent);
			SetChildClassesAsScriptWould(Shown, { ShownChildA, ShownChildB });
			if (!TestNotNull(TEXT("Editor"), OpenEditor(Parent, Parent)))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(Added, Parent);
			AfterEditorRefresh([this, Parent, Shown, ShownChildA, ShownChildB, Added]()
			{
				ExpectChildrenLaidOut(Parent, { Shown, Added });
				const USoundClassGraphNode* AddedNode = FindNode(Parent, Added);
				for (const USoundClass* ShownChild : { ShownChildA, ShownChildB })
				{
					const USoundClassGraphNode* ShownChildNode = FindNode(Parent, ShownChild);
					if (TestNotNull(TEXT("Shown grandchild node"), ShownChildNode) && AddedNode)
					{
						TestTrue(TEXT("Added child is a row below the shown subtree"), AddedNode->NodePosY - ShownChildNode->NodePosY >= 100);
					}
				}
			}, Done);
		});
	});

	Describe(TEXT("Relayout"), [this]()
	{
		LatentIt(TEXT("keeps a new child clear of its cousins' branches"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			USoundClass* FirstChild = NewSoundClass();
			USoundClass* SecondChild = NewSoundClass();
			SetChildClassesAsScriptWould(Parent, { First, Second });
			SetParentAsScriptWould(FirstChild, First);
			SetParentAsScriptWould(SecondChild, Second);
			if (!TestNotNull(TEXT("Editor"), OpenEditor(Parent, Parent)))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(NewSoundClass(), First);
			AfterEditorRefresh([this, Parent]()
			{
				ExpectNoOverlaps(Parent);
			}, Done);
		});

		LatentIt(TEXT("matches the layout a reopened editor shows"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			SetChildClassesAsScriptWould(Parent, { First, Second });
			if (!TestNotNull(TEXT("Editor"), OpenEditor(Parent, Parent)))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(NewSoundClass(), First);
			SetParentAsScriptWould(NewSoundClass(), Second);
			SetParentAsScriptWould(NewSoundClass(), First);
			AfterEditorRefresh([this, Parent]()
			{
				const TMap<const USoundClass*, FIntPoint> LiveLayout = GetLayout(Parent);
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Parent);
				if (!TestNotNull(TEXT("Reopened editor"), OpenEditor(Parent, Parent)))
				{
					return;
				}

				const TMap<const USoundClass*, FIntPoint> ReopenedLayout = GetLayout(Parent);
				TestEqual(TEXT("Node count"), LiveLayout.Num(), ReopenedLayout.Num());
				for (const TPair<const USoundClass*, FIntPoint>& Reopened : ReopenedLayout)
				{
					const FIntPoint* Live = LiveLayout.Find(Reopened.Key);
					if (TestNotNull(*FString::Printf(TEXT("Live node for %s"), *Reopened.Key->GetName()), Live))
					{
						TestEqual(*FString::Printf(TEXT("X of %s"), *Reopened.Key->GetName()), Live->X, Reopened.Value.X);
						TestEqual(*FString::Printf(TEXT("Y of %s"), *Reopened.Key->GetName()), Live->Y, Reopened.Value.Y);
					}
				}
			}, Done);
		});
	});

	Describe(TEXT("ReRoot"), [this]()
	{
		LatentIt(TEXT("redraws from the new top class when the edited class gets a parent"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			FSoundClassEditor* Editor = OpenEditor(Child, Child);
			if (!TestNotNull(TEXT("Editor"), Editor))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(Child, Parent);
			AfterEditorRefresh([this, Editor, Child, Parent]()
			{
				TestNull(TEXT("No editor claims the old top class"), FindEditor(Child));
				if (TestTrue(TEXT("The same editor now shows the parent's tree"), FindEditor(Parent) == Editor))
				{
					TestEqual(TEXT("Root"), Editor->GetRootSoundClass(), Parent);
				}
			}, Done);
		});

		LatentIt(TEXT("returns to the original top class when that class loses its new parent"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			FSoundClassEditor* Editor = OpenEditor(Child, Child);
			if (!TestNotNull(TEXT("Editor"), Editor))
			{
				Done.Execute();
				return;
			}

			SetParentAsScriptWould(Child, Parent);
			AfterEditorRefresh([this, Editor, Child, Parent, Done]()
			{
				TestEqual(TEXT("Root after parenting"), Editor->GetRootSoundClass(), Parent);

				SetParentAsScriptWould(Child, nullptr);
				AfterEditorRefresh([this, Editor, Child, Parent]()
				{
					TestNull(TEXT("No editor claims the parent"), FindEditor(Parent));
					if (TestTrue(TEXT("The same editor shows the child's tree again"), FindEditor(Child) == Editor))
					{
						TestEqual(TEXT("Root"), Editor->GetRootSoundClass(), Child);
					}
				}, Done);
			}, FDoneDelegate::CreateLambda([]() {}));
		});

		LatentIt(TEXT("stays on its tree when a class inside it loses its parent"), [this](const FDoneDelegate& Done)
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			SetParentAsScriptWould(Child, Parent);
			FSoundClassEditor* Editor = OpenEditor(Child, Parent);
			if (!TestNotNull(TEXT("Editor"), Editor))
			{
				Done.Execute();
				return;
			}

			// Removing a node from the graph or breaking its link clears its parent the same way.
			SetParentAsScriptWould(Child, nullptr);
			AfterEditorRefresh([this, Editor, Parent]()
			{
				if (TestTrue(TEXT("The same editor still shows the parent's tree"), FindEditor(Parent) == Editor))
				{
					TestEqual(TEXT("Root"), Editor->GetRootSoundClass(), Parent);
				}
			}, Done);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
