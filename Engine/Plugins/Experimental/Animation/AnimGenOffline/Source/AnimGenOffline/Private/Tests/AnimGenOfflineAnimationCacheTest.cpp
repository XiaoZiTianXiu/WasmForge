// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineAnimationCacheManager.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineModule.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace UE::AnimGenOffline::Tests
{
	// Overrides a console variable for the lifetime of the scope. An unknown name leaves the override inert,
	// so the owning test can report the rename through IsValid instead of crashing on a null variable.
	class FScopedAnimationGCConsoleOverride
	{
	public:
		FScopedAnimationGCConsoleOverride(const TCHAR* Name, int32 Value)
			: VariableName(Name)
			, Variable(IConsoleManager::Get().FindConsoleVariable(Name))
		{
			if (Variable != nullptr)
			{
				PreviousValue = Variable->GetString();
				PreviousFlags = Variable->GetFlags();
				Variable->Set(Value, ECVF_SetByConsole);
			}
		}

		~FScopedAnimationGCConsoleOverride()
		{
			if (Variable != nullptr)
			{
				Variable->Set(*PreviousValue, ECVF_SetByConsole);
				Variable->SetFlags(PreviousFlags);
			}
		}

		bool IsValid() const
		{
			return Variable != nullptr;
		}

		const FString& GetVariableName() const
		{
			return VariableName;
		}

	private:
		FString VariableName;
		IConsoleVariable* Variable = nullptr;
		FString PreviousValue;
		EConsoleVariableFlags PreviousFlags = ECVF_Default;
	};

	bool TestAnimationGCPolicy(FAutomationTestBase& Test)
	{
		FAnimGenOfflineAnimationGCPolicy Policy;
		Test.TestFalse(TEXT("No retired objects means no GC"), Policy.ShouldCollect(0, 0, 60, 60, 3, true));
		Test.TestFalse(TEXT("Recent small retirements do not collect"), Policy.ShouldCollect(1, 1024, 1, 60, 3, true));
		Test.TestTrue(TEXT("The count threshold requests cleanup"), Policy.ShouldCollect(8, 1024, 1, 60, 3, true));
		Test.TestTrue(TEXT("The memory estimate threshold requests cleanup"), Policy.ShouldCollect(1, 64 * 1024 * 1024, 1, 60, 3, true));
		Test.TestTrue(TEXT("Age prevents small caches accumulating indefinitely"), Policy.ShouldCollect(1, 1024, 30, 60, 3, true));
		Test.TestFalse(TEXT("Active work prevents cleanup"), Policy.ShouldCollect(100, 1024, 60, 60, 3, false));
		Test.TestFalse(TEXT("Recent user activity prevents cleanup"), Policy.ShouldCollect(100, 1024, 60, 60, 1, true));
		Test.TestFalse(TEXT("Repeated collections are throttled"), Policy.ShouldCollect(100, 1024, 60, 10, 3, true));
		Policy.bEnabled = false;
		Test.TestFalse(TEXT("The feature can be disabled"), Policy.ShouldCollect(100, 1024, 60, 60, 3, true));
		return true;
	}
}

// 1. Query the retirement policy at its object count, memory, and age thresholds.
// 2. Verify that active work, recent activity, collection throttling, and disabling the policy prevent collection.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimationGCPolicyTest,
	"Animation.AnimGenOffline.Core.Cache.GCPolicy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimGenOfflineAnimationGCPolicyTest::RunTest(const FString& Parameters)
{
	return UE::AnimGenOffline::Tests::TestAnimationGCPolicy(*this);
}

// 1. Publish a replacement animation with low retirement thresholds and retain an external owner of the old animation.
// 2. Verify that the external owner and an open transaction defer automatic collection.
// 3. Release those protections, tick idle maintenance, and verify full destruction of the retired animation while preserving the current one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAutomaticRetiredGCTest,
	"Animation.AnimGenOffline.Core.Cache.AutomaticRetiredGC", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimGenOfflineAutomaticRetiredGCTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	struct FGCState
	{
		TArray<TUniquePtr<FScopedAnimationGCConsoleOverride>> Overrides;
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section;
		TStrongObjectPtr<UAnimSequence> CurrentAnimation;
		TWeakObjectPtr<UAnimSequence> RetiredAnimation;
		double StartSeconds = 0.0;
	};
	const TSharedRef<FGCState> State = MakeShared<FGCState>();
	State->Overrides.Reserve(6);
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.Enabled"), 1));
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.MaxCount"), 1));
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.MaxMiB"), 0));
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.MaxAgeSeconds"), 0));
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.MinIntervalSeconds"), 0));
	State->Overrides.Add(MakeUnique<FScopedAnimationGCConsoleOverride>(TEXT("AnimGenOffline.RetiredAnimationGC.IdleSeconds"), 0));
	for (const TUniquePtr<FScopedAnimationGCConsoleOverride>& Override : State->Overrides)
	{
		if (!TestTrue(FString::Printf(TEXT("Console variable %s exists"), *Override->GetVariableName()), Override->IsValid()))
		{
			return false;
		}
	}
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,
		TestAssetPaths::MannyMesh));
	if (!TestNotNull(TEXT("GC fixture mesh"), Mesh.Get()))
	{
		return false;
	}
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	TStrongObjectPtr<UAnimSequence> PreviousAnimation(NewObject<UAnimSequence>(Section.Get()));
	TStrongObjectPtr<UAnimSequence> CurrentAnimation(NewObject<UAnimSequence>(Section.Get()));
	FAnimGenOfflineFrameData FrameData(3, {FName("root")}, FFrameRate(30, 1));
	for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
	{
		FrameData.SetBoneTransform(FrameIndex, 0, FTransform(FVector(FrameIndex * 10.0, 0.0, 0.0)));
	}
	FrameData.ToAnimSequence(Mesh.Get(), *PreviousAnimation);
	FrameData.ToAnimSequence(Mesh.Get(), *CurrentAnimation);
	FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
	if (!TestNotNull(TEXT("Animation cache manager"), CacheManager))
	{
		return false;
	}
	// The retirement list is a module singleton shared with every other test in the session, so only the
	// delta across this publication proves that publishing tracked the replaced animation.
	const int32 NumRetiredBefore = CacheManager->GetNumRetiredAnimations();
	Section->SetAnimSequence(*PreviousAnimation);
	Section->SetAnimSequence(*CurrentAnimation);
	TWeakObjectPtr<UAnimSequence> RetiredAnimation = PreviousAnimation.Get();
	TestEqual(TEXT("Publication automatically tracks retirement"),
		CacheManager->GetNumRetiredAnimations() - NumRetiredBefore, 1);
	CacheManager->Tick();
	TestTrue(TEXT("An external owner protects a retired animation"), RetiredAnimation.IsValid());
	PreviousAnimation.Reset();
	{
		const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "GCGate", "GC Safety Gate"));
		CacheManager->Tick();
		TestTrue(TEXT("An open transaction defers automatic collection"), RetiredAnimation.IsValid());
	}
	State->Section = MoveTemp(Section);
	State->CurrentAnimation = MoveTemp(CurrentAnimation);
	State->RetiredAnimation = RetiredAnimation;
	State->StartSeconds = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			FAnimGenOfflineAnimationCacheManager* LatentCacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
			if (!TestNotNull(TEXT("Animation cache manager during idle maintenance"), LatentCacheManager))
			{
				return true;
			}
			LatentCacheManager->Tick();
			if (State->RetiredAnimation.GetEvenIfUnreachable() != nullptr &&
				FPlatformTime::Seconds() - State->StartSeconds < 10.0)
			{
				return false;
			}
			TestNull(TEXT("Idle maintenance fully destroys the retired animation"), State->RetiredAnimation.GetEvenIfUnreachable());
			UAnimGenOfflineGeneratorSection* PublishedSection = State->Section.Get();
			if (!TestNotNull(TEXT("Publishing section survives idle maintenance"), PublishedSection))
			{
				return true;
			}
			TestEqual(TEXT("Idle maintenance preserves the current animation"), PublishedSection->GetAnimSequence(), State->CurrentAnimation.Get());
			return true;
		}));
	return true;
}
#endif
