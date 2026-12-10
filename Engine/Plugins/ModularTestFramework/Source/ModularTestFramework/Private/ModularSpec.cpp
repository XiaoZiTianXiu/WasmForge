// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularSpec.h"

#include "E2E/MTFEnv.h"
#include "E2E/ModularTestE2ESuite.h"
#include "ModularTestLog.h"
#include "ModularTestSuite.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularSpec)

void UModularSpec::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}

	for (TFieldIterator<FProperty> Iter(GetClass()); Iter; ++Iter)
	{
		FProperty* Property = *Iter;
		if (Property->GetOwnerClass() == UModularSpec::StaticClass()
			|| Property->GetOwnerClass() == UModularTest::StaticClass()
			|| Property->GetOwnerClass() == UObject::StaticClass())
		{
			continue;
		}
		ensureMsgf(Property->HasAnyPropertyFlags(CPF_Transient),
			TEXT("UModularSpec subclass '%ls' has non-Transient UPROPERTY '%ls'. Per-test state belongs on the Suite. Mark Transient or move."),
			*GetClass()->GetName(), *Property->GetName());
	}
}

void UModularSpec::Describe(const FString& Desc, TFunction<void()> InnerFn)
{
	PushDescription(Desc);
	const int32 OriginalBeforeEachCount = BeforeEachStack.Num();
	const int32 OriginalAfterEachCount = AfterEachStack.Num();

	InnerFn();

	ensureMsgf(OriginalBeforeEachCount <= BeforeEachStack.Num(), TEXT("UModularSpec::Describe: BeforeEachStack underflow inside '%ls'"), *Desc);
	BeforeEachStack.SetNum(OriginalBeforeEachCount, EAllowShrinking::No);

	ensureMsgf(OriginalAfterEachCount <= AfterEachStack.Num(), TEXT("UModularSpec::Describe: AfterEachStack underflow inside '%ls'"), *Desc);
	AfterEachStack.SetNum(OriginalAfterEachCount, EAllowShrinking::No);

	PopDescription();
}

bool UModularSpec::IsTestComplete_Implementation()
{
	return bLatentTestComplete;
}

void UModularSpec::It(const FString& Name, TFunction<void()> Body)
{
	PushDescription(Name);

	if (bIsDiscoveryMode)
	{
		DiscoveredPathsOut->Add(GetDescription());
	}
	else if (GetDescription() == TestIdToExecute)
	{
		ensureAlwaysMsgf(bLatentTestComplete, TEXT("bLatentTestComplete was false when test '%s' started!"), *Name);

		bool bSetupOk = true;
		for (int32 Index = 0; Index < BeforeEachStack.Num(); ++Index)
		{
			BeforeEachStack[Index]();
			if (HasFatalFailure())
			{
				bSetupOk = false;
				break;
			}
		}

		if (bSetupOk)
		{
			Body();
		}

		for (int32 Index = AfterEachStack.Num() - 1; Index >= 0; --Index)
		{
			AfterEachStack[Index]();
		}
	}

	PopDescription();
}

void UModularSpec::LatentIt(const FString& Name, TFunction<void(TFunction<void()>)> Body)
{
	PushDescription(Name);

	if (bIsDiscoveryMode)
	{
		DiscoveredPathsOut->Add(GetDescription());
	}
	else if (GetDescription() == TestIdToExecute)
	{
		ensureAlwaysMsgf(bLatentTestComplete, TEXT("bLatentTestComplete was false when test '%s' started!"), *Name);

		bool bSetupOk = true;
		for (int32 Index = 0; Index < BeforeEachStack.Num(); ++Index)
		{
			BeforeEachStack[Index]();
			if (HasFatalFailure())
			{
				bSetupOk = false;
				break;
			}
		}

		if (bSetupOk)
		{
			bLatentTestComplete = false;
			Body([WeakThis = TWeakObjectPtr<UModularSpec>(this), bDoneFired = MakeShared<bool>(false), LatentAfterEachStack = AfterEachStack]()
			{
				if (*bDoneFired)
				{
					ensureAlwaysMsgf(false, TEXT("LatentIt Done() called more than once -- ignoring duplicate call."));
					return;
				}
				*bDoneFired = true;

				if (UModularSpec* Spec = WeakThis.Get();
					ensureAlways(Spec))
				{
					for (int32 Index = LatentAfterEachStack.Num() - 1; Index >= 0; --Index)
					{
						LatentAfterEachStack[Index]();
					}
					Spec->bLatentTestComplete = true;
				}
			});
		}
		else
		{
			for (int32 Index = AfterEachStack.Num() - 1; Index >= 0; --Index)
			{
				AfterEachStack[Index]();
			}
		}
	}

	PopDescription();
}

void UModularSpec::BeforeEach(TFunction<void()> Body)
{
	BeforeEachStack.Push(Body);
}

void UModularSpec::AfterEach(TFunction<void()> Body)
{
	AfterEachStack.Push(Body);
}

void UModularSpec::xDescribe(const FString&, TFunction<void()>)
{
}

void UModularSpec::xIt(const FString&, TFunction<void()>)
{
}

UMTFEnv* UModularSpec::Env() const
{
	UModularTestSuite* Suite = BoundSuite.Get();
	checkf(Suite != nullptr, TEXT("UModularSpec::Env() called outside an active test dispatch. Only valid inside It / Before* / After* lambdas."));
	return UE2EModularTestSuite::GetEnv(Suite);
}

void UModularSpec::EnumerateTestPaths(TArray<FString>& OutPaths)
{
	bIsDiscoveryMode = true;
	DiscoveredPathsOut = &OutPaths;
	Description.Reset();
	BeforeEachStack.Reset();
	AfterEachStack.Reset();

	Define();

	bIsDiscoveryMode = false;
	DiscoveredPathsOut = nullptr;
}

void UModularSpec::RunPath(const FString& Path)
{
	TestIdToExecute = Path;
	Description.Reset();
	BeforeEachStack.Reset();
	AfterEachStack.Reset();
	bLatentTestComplete = true;

	Define();

	TestIdToExecute.Reset();
}

void UModularSpec::PushDescription(const FString& Desc)
{
	Description.Add(Desc);
}

void UModularSpec::PopDescription()
{
	Description.RemoveAt(Description.Num() - 1);
}

FString UModularSpec::GetDescription() const
{
	FString Composed;
	for (int32 Index = 0; Index < Description.Num(); ++Index)
	{
		if (Description[Index].IsEmpty())
		{
			continue;
		}
		if (Composed.IsEmpty())
		{
			Composed = Description[Index];
		}
		else
		{
			Composed = FString::Printf(TEXT("%ls.%ls"), *Composed, *Description[Index]);
		}
	}
	return Composed;
}
