// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimSequenceLevelSequenceLink.h"
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "LevelSequence.h"
#include "LevelSequenceAnimSequenceLink.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Sequencer::LinkedAnimSequenceTests
{

/**
 * Pins Sequencer.DuplicateLinkedAnimSequence for the test and restores it after. Sets at the cvar's current priority
 * (at least code) so a value set from the console earlier in the session cannot silently outrank the test's.
 */
struct FScopedDuplicateLinkedAnimsCVar
{
	explicit FScopedDuplicateLinkedAnimsCVar(const bool bInValue)
		: Variable(IConsoleManager::Get().FindConsoleVariable(TEXT("Sequencer.DuplicateLinkedAnimSequence")))
		, bSavedValue(Variable && Variable->GetBool())
	{
		if (Variable)
		{
			Variable->SetWithCurrentPriority(bInValue, NAME_None, ECVF_SetByConsole, ECVF_SetByCode);
		}
	}

	~FScopedDuplicateLinkedAnimsCVar()
	{
		if (Variable)
		{
			Variable->SetWithCurrentPriority(bSavedValue, NAME_None, ECVF_SetByConsole, ECVF_SetByCode);
		}
	}

	IConsoleVariable* Variable;
	bool bSavedValue;
};

static ULevelSequence* MakeLevelSequence()
{
	ULevelSequence* const LevelSequence = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	LevelSequence->Initialize();
	return LevelSequence;
}

/**
 * A transient anim sequence set up the way the anim sequence factory does it: a skeleton and an initialized data
 * model. A bare NewObject anim has no movie scene, and the sequencer data model validates itself on duplication and
 * reports errors for the missing pieces, which fails the test.
 */
static UAnimSequence* MakeAnimSequence(const TCHAR* const InBaseName)
{
	USkeleton* const Skeleton = NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient);
	{
		FReferenceSkeletonModifier SkeletonModifier(Skeleton);
		SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
	}

	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), FName(InBaseName));
	UAnimSequence* const AnimSequence = NewObject<UAnimSequence>(GetTransientPackage(), Name, RF_Transient);
	AnimSequence->SetSkeleton(Skeleton);

	IAnimationDataController& Controller = AnimSequence->GetController();
	Controller.OpenBracket(NSLOCTEXT("LinkedAnimSequenceTests", "CreateAnimSequence", "Creating Animation Sequence"), /*bShouldTransact=*/false);
	Controller.InitializeModel();
	Controller.SetNumberOfFrames(FFrameNumber(1), /*bShouldTransact=*/false);
	Controller.CloseBracket(/*bShouldTransact=*/false);
	AnimSequence->WaitOnExistingCompression();

	return AnimSequence;
}

/** A level sequence with one binding linked to one anim sequence, and the anim's back-link to it */
static ULevelSequence* MakeLinkedLevelSequence(UAnimSequence*& OutAnimSequence, FGuid& OutBinding)
{
	ULevelSequence* const LevelSequence = MakeLevelSequence();
	OutBinding = FGuid::NewGuid();
	OutAnimSequence = MakeAnimSequence(TEXT("DuplicationTestAnim"));

	ULevelSequenceAnimSequenceLink* const LevelAnimLink = NewObject<ULevelSequenceAnimSequenceLink>(LevelSequence, NAME_None, RF_Public | RF_Transactional);
	FLevelSequenceAnimSequenceLinkItem& Item = LevelAnimLink->AnimSequenceLinks.AddDefaulted_GetRef();
	Item.SkelTrackGuid = OutBinding;
	Item.SetAnimSequence(OutAnimSequence);
	Cast<IInterface_AssetUserData>(LevelSequence)->AddAssetUserData(LevelAnimLink);

	UAnimSequenceLevelSequenceLink* const AnimLevelLink = NewObject<UAnimSequenceLevelSequenceLink>(OutAnimSequence, NAME_None, RF_Public | RF_Transactional);
	AnimLevelLink->SetLevelSequence(LevelSequence);
	AnimLevelLink->SkelTrackGuid = OutBinding;
	Cast<IInterface_AssetUserData>(OutAnimSequence)->AddAssetUserData(AnimLevelLink);

	return LevelSequence;
}

} // namespace UE::Sequencer::LinkedAnimSequenceTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLinkedAnimSequenceDuplicateLevelSequenceTest
	, "System.Engine.Sequencer.LinkedAnimSequences.DuplicateLevelSequence"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLinkedAnimSequenceDuplicateLevelSequenceTest::RunTest(const FString& InParameters)
{
	using namespace UE::Sequencer::LinkedAnimSequenceTests;

	const FScopedDuplicateLinkedAnimsCVar CVarGuard(false);

	UAnimSequence* AnimSequence = nullptr;
	FGuid Binding;
	ULevelSequence* const Original = MakeLinkedLevelSequence(AnimSequence, Binding);

	// The default: a duplicate must not share links with the original, or saving it re-exports over the original's anim
	ULevelSequence* const Duplicate = Cast<ULevelSequence>(StaticDuplicateObject(Original, GetTransientPackage()));
	UTEST_NOT_NULL(TEXT("The level sequence duplicated"), Duplicate);
	UTEST_NULL(TEXT("The duplicate carries no anim sequence links")
		, Cast<IInterface_AssetUserData>(Duplicate)->GetAssetUserData<ULevelSequenceAnimSequenceLink>());

	// The original keeps everything
	const ULevelSequenceAnimSequenceLink* const OriginalLinks = Cast<IInterface_AssetUserData>(Original)->GetAssetUserData<ULevelSequenceAnimSequenceLink>();
	UTEST_NOT_NULL(TEXT("The original keeps its links"), OriginalLinks);
	UTEST_EQUAL(TEXT("The original's link is intact"), OriginalLinks->AnimSequenceLinks.Num(), 1);

	const UAnimSequenceLevelSequenceLink* const BackLink = Cast<IInterface_AssetUserData>(AnimSequence)->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
	UTEST_NOT_NULL(TEXT("The anim sequence keeps its back-link"), BackLink);
	UTEST_TRUE(TEXT("The back-link still points at the original"), BackLink->PathToLevelSequence == FSoftObjectPath(Original));

	// PIE duplication is not an asset operation and leaves the links alone
	FObjectDuplicationParameters PIEParameters(Original, GetTransientPackage());
	PIEParameters.DestName = MakeUniqueObjectName(GetTransientPackage(), ULevelSequence::StaticClass(), TEXT("DuplicationTestSequencePIE"));
	PIEParameters.DuplicateMode = EDuplicateMode::PIE;
	ULevelSequence* const PIEDuplicate = Cast<ULevelSequence>(StaticDuplicateObjectEx(PIEParameters));
	UTEST_NOT_NULL(TEXT("The level sequence duplicated for PIE"), PIEDuplicate);
	UTEST_NOT_NULL(TEXT("PIE duplication keeps the links")
		, Cast<IInterface_AssetUserData>(PIEDuplicate)->GetAssetUserData<ULevelSequenceAnimSequenceLink>());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLinkedAnimSequenceDuplicateAnimSequenceTest
	, "System.Engine.Sequencer.LinkedAnimSequences.DuplicateAnimSequence"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLinkedAnimSequenceDuplicateAnimSequenceTest::RunTest(const FString& InParameters)
{
	using namespace UE::Sequencer::LinkedAnimSequenceTests;

	// Duplicating an anim sequence compresses it from PostLoad, before its own AssetImportData subobject is post-loaded, once per duplicate
	AddExpectedMessagePlain(TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	UAnimSequence* AnimSequence = nullptr;
	FGuid Binding;
	ULevelSequence* const Original = MakeLinkedLevelSequence(AnimSequence, Binding);

	// A duplicated anim must not claim the original's level sequence
	UAnimSequence* const DuplicateAnim = Cast<UAnimSequence>(StaticDuplicateObject(AnimSequence, GetTransientPackage()));
	UTEST_NOT_NULL(TEXT("The anim sequence duplicated"), DuplicateAnim);

	const UAnimSequenceLevelSequenceLink* const DuplicateBackLink = Cast<IInterface_AssetUserData>(DuplicateAnim)->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
	UTEST_NOT_NULL(TEXT("The duplicated back-link user data still exists"), DuplicateBackLink);
	UTEST_FALSE(TEXT("The duplicated back-link no longer points anywhere"), DuplicateBackLink->PathToLevelSequence.IsValid());
	UTEST_FALSE(TEXT("The duplicated back-link no longer names a binding"), DuplicateBackLink->SkelTrackGuid.IsValid());

	const UAnimSequenceLevelSequenceLink* const OriginalBackLink = Cast<IInterface_AssetUserData>(AnimSequence)->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
	UTEST_NOT_NULL(TEXT("The original anim keeps its back-link"), OriginalBackLink);
	UTEST_TRUE(TEXT("The original back-link still points at the level sequence"), OriginalBackLink->PathToLevelSequence == FSoftObjectPath(Original));

	// PIE duplication is not an asset operation, so the back-link travels untouched
	FObjectDuplicationParameters PIEParameters(AnimSequence, GetTransientPackage());
	PIEParameters.DestName = MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), TEXT("DuplicationTestAnimPIE"));
	PIEParameters.DuplicateMode = EDuplicateMode::PIE;
	UAnimSequence* const PIEDuplicate = Cast<UAnimSequence>(StaticDuplicateObjectEx(PIEParameters));
	UTEST_NOT_NULL(TEXT("The anim sequence duplicated for PIE"), PIEDuplicate);

	const UAnimSequenceLevelSequenceLink* const PIEBackLink = Cast<IInterface_AssetUserData>(PIEDuplicate)->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
	UTEST_NOT_NULL(TEXT("The PIE duplicate keeps back-link user data"), PIEBackLink);
	UTEST_TRUE(TEXT("PIE duplication leaves the back-link pointing at the level sequence"), PIEBackLink->PathToLevelSequence == FSoftObjectPath(Original));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
