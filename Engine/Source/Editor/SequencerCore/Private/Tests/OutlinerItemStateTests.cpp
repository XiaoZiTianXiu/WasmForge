// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MVVM/Extensions/IDeactivatableExtension.h"
#include "MVVM/Extensions/ILockableExtension.h"
#include "MVVM/Extensions/IMutableExtension.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "MVVM/ViewModels/ViewModelHierarchy.h"
#include "Scripting/OutlinerScriptingObject.h"
#include "Scripting/ViewModelScriptingStruct.h"
#include "UObject/Package.h"

namespace UE::Sequencer::Tests::OutlinerItemState
{
	/** An outliner row that can be locked, muted and deactivated, and that can hold rows of its own. */
	class FTestItemModel
		: public FViewModel
		, public ILockableExtension
		, public IMutableExtension
		, public IDeactivatableExtension
	{
	public:
		UE_SEQUENCER_DECLARE_CASTABLE(FTestItemModel, FViewModel, ILockableExtension, IMutableExtension, IDeactivatableExtension);

		explicit FTestItemModel(bool bInIsInheritable = true)
			: bIsInheritable(bInIsInheritable)
		{
			RegisterChildList(&Children);
		}

		void AddChild(const TSharedPtr<FViewModel>& Child)
		{
			GetChildrenForList(&Children).AddChild(Child);
		}

		ELockableLockState GetLockState() const override
		{
			return bIsLocked ? ELockableLockState::Locked : ELockableLockState::None;
		}
		void SetIsLocked(bool bInIsLocked) override
		{
			bIsLocked = bInIsLocked;
		}

		bool IsMuted() const override
		{
			return bIsMuted;
		}
		void SetIsMuted(bool bInIsMuted) override
		{
			bIsMuted = bInIsMuted;
		}

		bool IsDeactivated() const override
		{
			return bIsDeactivated;
		}
		void SetIsDeactivated(const bool bInIsDeactivated) override
		{
			bIsDeactivated = bInIsDeactivated;
		}

		bool IsInheritable() const override
		{
			return bIsInheritable;
		}

		bool bIsLocked = false;
		bool bIsMuted = false;
		bool bIsDeactivated = false;

	private:
		bool bIsInheritable = true;
		FViewModelListHead Children{ EViewModelListType::Outliner };
	};

	/** An outliner row that groups other rows and has no state of its own, like a folder. */
	class FTestGroupModel : public FViewModel
	{
	public:
		UE_SEQUENCER_DECLARE_CASTABLE(FTestGroupModel, FViewModel);

		FTestGroupModel()
		{
			RegisterChildList(&Children);
		}

		void AddChild(const TSharedPtr<FViewModel>& Child)
		{
			GetChildrenForList(&Children).AddChild(Child);
		}

	private:
		FViewModelListHead Children{ EViewModelListType::Outliner };
	};

	UE_SEQUENCER_DEFINE_CASTABLE(FTestItemModel);
	UE_SEQUENCER_DEFINE_CASTABLE(FTestGroupModel);

	/** A group holding a row whose sections are shown as rows below it, the way an expanded track or layer is shown. */
	struct FTestTree
	{
		TSharedPtr<FTestGroupModel> Group = MakeShared<FTestGroupModel>();
		TSharedPtr<FTestItemModel> Row = MakeShared<FTestItemModel>();
		TSharedPtr<FTestItemModel> Section = MakeShared<FTestItemModel>();
		TSharedPtr<FTestItemModel> UninheritableSection = MakeShared<FTestItemModel>(false);

		FTestTree()
		{
			Group->AddChild(Row);
			Row->AddChild(Section);
			Row->AddChild(UninheritableSection);
		}
	};
}

/**
 * Locking an outliner row locks what is shown below it, whether the lock comes from the outliner's lock column or from
 * the outliner scripting object: both go through SetOutlinerItemLocked.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOutlinerItemStateLockTest,
	"System.Engine.Sequencer.OutlinerItemState.Lock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOutlinerItemStateLockTest::RunTest(const FString&)
{
	using namespace UE::Sequencer;
	using namespace UE::Sequencer::Tests::OutlinerItemState;

	FTestTree Tree;
	SetOutlinerItemLocked(Tree.Row, true);
	TestTrue(TEXT("Locking a row locks it"), Tree.Row->bIsLocked);
	TestTrue(TEXT("Locking a row locks the sections shown below it"), Tree.Section->bIsLocked && Tree.UninheritableSection->bIsLocked);

	SetOutlinerItemLocked(Tree.Group, false);
	TestFalse(TEXT("Unlocking a group unlocks every row below it"), Tree.Row->bIsLocked || Tree.Section->bIsLocked || Tree.UninheritableSection->bIsLocked);

	USequencerOutlinerScriptingObject* Outliner = NewObject<USequencerOutlinerScriptingObject>(GetTransientPackage());
	Outliner->SetLockedNodes({ FSequencerViewModelScriptingStruct(Tree.Row) }, true);
	TestTrue(TEXT("The scripting object locks the row"), Tree.Row->bIsLocked);
	TestTrue(TEXT("The scripting object locks the sections shown below the row"), Tree.Section->bIsLocked && Tree.UninheritableSection->bIsLocked);
	return true;
}

/**
 * Muting and deactivating follow the outliner's columns: a row that has the state takes it alone, and a row without it,
 * such as a folder, passes it to the inheritable rows below it. The outliner scripting object behaves the same way.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOutlinerItemStateMuteAndDeactivateTest,
	"System.Engine.Sequencer.OutlinerItemState.MuteAndDeactivate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOutlinerItemStateMuteAndDeactivateTest::RunTest(const FString&)
{
	using namespace UE::Sequencer;
	using namespace UE::Sequencer::Tests::OutlinerItemState;

	{
		FTestTree Tree;
		SetOutlinerItemMuted(Tree.Row, true);
		SetOutlinerItemDeactivated(Tree.Row, true);
		TestTrue(TEXT("A mutable row is muted"), Tree.Row->bIsMuted);
		TestFalse(TEXT("Muting a mutable row leaves the rows below it alone"), Tree.Section->bIsMuted);
		TestTrue(TEXT("A deactivatable row is deactivated"), Tree.Row->bIsDeactivated);
		TestFalse(TEXT("Deactivating a deactivatable row leaves the rows below it alone"), Tree.Section->bIsDeactivated);
	}

	{
		FTestTree Tree;
		SetOutlinerItemMuted(Tree.Group, true);
		SetOutlinerItemDeactivated(Tree.Group, true);
		TestTrue(TEXT("Muting a group mutes the inheritable rows below it"), Tree.Row->bIsMuted && Tree.Section->bIsMuted);
		TestFalse(TEXT("Muting a group skips rows that are not inheritable"), Tree.UninheritableSection->bIsMuted);
		TestTrue(TEXT("Deactivating a group deactivates the inheritable rows below it"), Tree.Row->bIsDeactivated && Tree.Section->bIsDeactivated);
		TestFalse(TEXT("Deactivating a group skips rows that are not inheritable"), Tree.UninheritableSection->bIsDeactivated);
	}

	{
		FTestTree Tree;
		USequencerOutlinerScriptingObject* Outliner = NewObject<USequencerOutlinerScriptingObject>(GetTransientPackage());
		Outliner->SetMuteNodes({ FSequencerViewModelScriptingStruct(Tree.Group) }, true);
		Outliner->SetDeactivatedNodes({ FSequencerViewModelScriptingStruct(Tree.Group) }, true);
		TestTrue(TEXT("The scripting object mutes the inheritable rows below a group"), Tree.Row->bIsMuted && Tree.Section->bIsMuted);
		TestTrue(TEXT("The scripting object deactivates the inheritable rows below a group"), Tree.Row->bIsDeactivated && Tree.Section->bIsDeactivated);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
