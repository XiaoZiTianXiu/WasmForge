// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Debugging - console variables.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "HAL/IConsoleManager.h"

namespace UE::UAF::Coverage::CVars
{
	struct FCVarCase
	{
		const TCHAR* Name;
		TArray<FString> Values;	// values to cycle through before restoring the original
	};

	// G4-141: the undocumented UAF CVars from the 10.09 source sweep (ed_cvars.txt + coverage plan row)
	static TArray<FCVarCase> GetSweepCases()
	{
		return {
			{ TEXT("UAF.ForceBoneTransformType"),                    { TEXT("-1"), TEXT("0"), TEXT("1"), TEXT("2"), TEXT("3") } },
			{ TEXT("a.AnimNext.EnableSyncLog"),                      { TEXT("1"), TEXT("0") } },
			{ TEXT("a.AnimNext.SyncGroupMode"),                      { TEXT("0"), TEXT("1"), TEXT("2") } },
			{ TEXT("a.AnimNextForceAnimBP"),                         { TEXT("1"), TEXT("0") } },
			{ TEXT("UAF.MaxGraphUpdateLoopCount"),                   { TEXT("1"), TEXT("64") } },
			{ TEXT("UAF.CrashHandlerEnabled"),                       { TEXT("0"), TEXT("1") } },
			{ TEXT("a.UAF.EnableUAFBrowser"),                        { TEXT("0"), TEXT("1") } },
			{ TEXT("a.UAF.MotionMatchingNode.DebugPlayRateEnabled"), { TEXT("1"), TEXT("0") } },
			{ TEXT("UAF.ControlRig.Debug"),                          { TEXT("1"), TEXT("0") } },
			{ TEXT("UAF.ControlRig.Enable"),                         { TEXT("0"), TEXT("1") } },
			{ TEXT("UAF.ShowBakedAnimNodeDesc"),                     { TEXT("1"), TEXT("0") } },
			{ TEXT("a.UAF.Steering.Enabled"),                        { TEXT("0"), TEXT("1") } },
			{ TEXT("a.UAF.OffsetRootBone.Enabled"),                  { TEXT("0"), TEXT("1") } },
			{ TEXT("a.UAF.OffsetRootBone.Enable"),                   { TEXT("0"), TEXT("1") } },
			{ TEXT("UAF.ValidateInboundTickPrerequisites"),          { TEXT("1"), TEXT("0") } },
		};
	}

	// Registered only when compiled in (UE_UAF_ENABLE_ANIM_NODE_CLUSTERS); swept when present
	static const TCHAR* OptionalCVars[] = { TEXT("UAF.EnableAnimNodeClusters") };

	static void SetCVar(IConsoleVariable* InVariable, const FString& InValue)
	{
		// Writes at the CVar's current priority (as FTestConsoleVariable does), so the set always applies and the later
		// restore leaves the CVar at the priority it had before the test instead of raising it to SetByCode
		InVariable->SetWithCurrentPriority(*InValue);
	}

TEST_CLASS(FUAFCVarTests, "Animation.UAF.Coverage.Debugging")
{
	TMap<FString, FString> OriginalValues;

	AFTER_EACH()
	{
		// Never leave a CVar changed, even when an assertion stopped the test early
		for (const TPair<FString, FString>& Pair : OriginalValues)
		{
			if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(*Pair.Key))
			{
				SetCVar(Variable, Pair.Value);
			}
		}
		OriginalValues.Reset();
	}

	// CovID: G4-141 - Undocumented CVar sweep: every UAF CVar is registered, takes each value while the editor keeps
	// ticking (no crash/ensure), and is restored to its default afterwards
	TEST_METHOD(CVarSweep_EveryValueAppliesAndDefaultsRestore)
	{
		TSharedRef<int32> CaseIndex = MakeShared<int32>(0);
		TSharedRef<int32> ValueIndex = MakeShared<int32>(0);
		TSharedRef<uint64> FrameAtSet = MakeShared<uint64>(0);
		TSharedRef<TArray<FCVarCase>> Cases = MakeShared<TArray<FCVarCase>>(GetSweepCases());
		for (const TCHAR* Optional : OptionalCVars)
		{
			if (IConsoleManager::Get().FindConsoleVariable(Optional))
			{
				Cases->Add({ Optional, { TEXT("0"), TEXT("1") } });
			}
		}
		TSharedRef<TArray<FString>> Failures = MakeShared<TArray<FString>>();

		TestCommandBuilder
			.Do(TEXT("Every swept CVar is registered; remember defaults"), [this, Cases]()
			{
				TArray<FString> Missing;
				for (const FCVarCase& Case : *Cases)
				{
					IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Case.Name);
					if (Variable == nullptr)
					{
						Missing.Add(Case.Name);
						continue;
					}
					OriginalValues.Add(Case.Name, Variable->GetString());
				}
				ASSERT_THAT(IsTrue(Missing.IsEmpty(), FString::Printf(TEXT("Unregistered UAF CVars: %s"), *FString::Join(Missing, TEXT(", ")))));
			})
			.Until(TEXT("Apply each value of each CVar, letting frames run between values"), [this, Cases, CaseIndex, ValueIndex, FrameAtSet, Failures]()
			{
				if (*CaseIndex >= Cases->Num())
				{
					return true;
				}
				// Let three frames run with the current value before moving on
				if (*FrameAtSet != 0 && GFrameCounter < *FrameAtSet + 3)
				{
					return false;
				}
				const FCVarCase& Case = (*Cases)[*CaseIndex];
				IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Case.Name);
				if (Variable == nullptr || *ValueIndex >= Case.Values.Num())
				{
					if (Variable)
					{
						SetCVar(Variable, OriginalValues.FindChecked(Case.Name));
					}
					++(*CaseIndex);
					*ValueIndex = 0;
					*FrameAtSet = 0;
					return false;
				}
				const FString& Value = Case.Values[*ValueIndex];
				SetCVar(Variable, Value);
				// Bool variables report "true"/"false"; compare numerically
				if (!FMath::IsNearlyEqual(Variable->GetFloat(), FCString::Atof(*Value)))
				{
					Failures->Add(FString::Printf(TEXT("%s set to %s reads back %s"), Case.Name, *Value, *Variable->GetString()));
				}
				++(*ValueIndex);
				*FrameAtSet = GFrameCounter;
				return false;
			}, FTimespan::FromSeconds(60))
			.Then(TEXT("Every CVar is back at its default"), [this, Cases, Failures]()
			{
				ASSERT_THAT(IsTrue(Failures->IsEmpty(), FString::Join(*Failures, TEXT(", "))));
				TArray<FString> NotRestored;
				for (const FCVarCase& Case : *Cases)
				{
					IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Case.Name);
					if (Variable && Variable->GetString() != OriginalValues.FindChecked(Case.Name))
					{
						NotRestored.Add(FString::Printf(TEXT("%s=%s (default %s)"), Case.Name, *Variable->GetString(), *OriginalValues.FindChecked(Case.Name)));
					}
				}
				ASSERT_THAT(IsTrue(NotRestored.IsEmpty(), FString::Join(NotRestored, TEXT(", "))));
			});
	}

	// CovID: G4-138 - a.UAF.OffsetRootBone.Enabled vs .Enable: source has two independent CVars (anim op reads '.Enabled',
	// UAFOffsetRootBoneAnimOp.cpp:16; legacy trait reads '.Enable', OffsetRootBoneTrait.cpp:14). This pins the real behaviour:
	// turning '.Enabled' off leaves the legacy trait's '.Enable' on.
	TEST_METHOD(OffsetRootBone_EnabledAndEnableAreIndependentCVars)
	{
		IConsoleVariable* AnimOpVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.OffsetRootBone.Enabled"));
		IConsoleVariable* TraitVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.OffsetRootBone.Enable"));
		ASSERT_THAT(IsNotNull(AnimOpVariable, TEXT("a.UAF.OffsetRootBone.Enabled (anim op) is not registered")));
		ASSERT_THAT(IsNotNull(TraitVariable, TEXT("a.UAF.OffsetRootBone.Enable (legacy trait) is not registered")));
		ASSERT_THAT(IsTrue(AnimOpVariable != TraitVariable));
		OriginalValues.Add(TEXT("a.UAF.OffsetRootBone.Enabled"), AnimOpVariable->GetString());
		OriginalValues.Add(TEXT("a.UAF.OffsetRootBone.Enable"), TraitVariable->GetString());

		SetCVar(AnimOpVariable, TEXT("1"));
		SetCVar(TraitVariable, TEXT("1"));
		SetCVar(AnimOpVariable, TEXT("0"));
		ASSERT_THAT(IsFalse(AnimOpVariable->GetBool()));
		ASSERT_THAT(IsTrue(TraitVariable->GetBool(), TEXT("Setting '.Enabled' 0 changed the legacy trait's '.Enable'")));
	}

#if UAF_COVERAGE_KNOWN_BUGS
	// CovID: G4-138 - KNOWN BUG (docs DOC-357 claim "a.UAF.OffsetRootBone.Enabled 0 turns Offset Root Bone off everywhere").
	// Symptom: legacy trait graphs keep offsetting the root because OffsetRootBoneTrait.cpp:14 reads the separate
	// 'a.UAF.OffsetRootBone.Enable'. Repro: a.UAF.OffsetRootBone.Enabled 0 with a legacy trait-graph character; root still offsets.
	// Expected once fixed (alias/consolidate): turning '.Enabled' off also turns the legacy switch off.
	TEST_METHOD(OffsetRootBone_EnabledTurnsOffEverywhere_KnownBug)
	{
		IConsoleVariable* AnimOpVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.OffsetRootBone.Enabled"));
		IConsoleVariable* TraitVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.OffsetRootBone.Enable"));
		ASSERT_THAT(IsNotNull(AnimOpVariable));
		OriginalValues.Add(TEXT("a.UAF.OffsetRootBone.Enabled"), AnimOpVariable->GetString());
		if (TraitVariable)
		{
			OriginalValues.Add(TEXT("a.UAF.OffsetRootBone.Enable"), TraitVariable->GetString());
		}
		SetCVar(AnimOpVariable, TEXT("0"));
		ASSERT_THAT(IsTrue(TraitVariable == nullptr || !TraitVariable->GetBool(), TEXT("Legacy trait switch still on after '.Enabled' 0")));
	}
#endif
};

} // namespace UE::UAF::Coverage::CVars

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
