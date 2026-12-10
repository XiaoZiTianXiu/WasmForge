// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtr.h"
#include "ModularSpec.generated.h"

class UMTFEnv;
class UModularTestSuite;

/**
 * Modular Test Framework BDD-style test container; modern equivalent to
 * IMPLEMENT_BDD_AUTOMATION_TEST. To create a new spec, subclass UModularSpec
 * and override Define() to declare cases:
 *     void Define() override
 *     {
 *         Describe(TEXT("MyFeature"), [this]
 *         {
 *             BeforeEach([this] { Foo = MakeFoo(); });
 *             AfterEach([this] { Foo.Reset(); });
 *             It(TEXT("does X"), [this] { TestEqual(TEXT("X"), Foo->X, 42); });
 *             It(TEXT("does Y"), [this] { ... });
 *         });
 *     }
 * Each It node becomes a separately-runnable test in CI and SessionFrontend.
 */
// Per-test state must live on the bound Suite, not on the Spec instance; the Spec is shared across dispatches.
UCLASS(Abstract, MinimalAPI)
class UModularSpec : public UModularTest
{
	GENERATED_BODY()

public:
	// Invoked once at discovery, then once per dispatched It (so a spec with N Its calls Define() N+1 times). Keep side-effect-free.
	virtual void Define() {}

	MODULARTESTFRAMEWORK_API virtual void PostInitProperties() override;

	MODULARTESTFRAMEWORK_API void EnumerateTestPaths(TArray<FString>& OutPaths);
	MODULARTESTFRAMEWORK_API void RunPath(const FString& Path);

protected:
	// Open a nested context node; nest other Describes / Its inside InnerFn.
	MODULARTESTFRAMEWORK_API void Describe(const FString& Desc, TFunction<void()> InnerFn);

	// Declare a runnable test case under the enclosing Describe.
	MODULARTESTFRAMEWORK_API void It(const FString& Name, TFunction<void()> Body);

	// Declare an async test case. Body receives a Done callback; call Done() when async work
	// completes. AfterEach hooks run inside Done rather than immediately after Body returns, so
	// they observe the final async state.
	MODULARTESTFRAMEWORK_API void LatentIt(const FString& Name, TFunction<void(TFunction<void()> Done)> Body);

	// Per-It setup hook; runs before each It in this Describe and any nested Describes. Stack short-circuits on first fatal failure.
	MODULARTESTFRAMEWORK_API void BeforeEach(TFunction<void()> Body);

	// Per-It teardown hook; runs after each It in this Describe and any nested Describes. Runs even on failed setup, so guard reads against partial state.
	MODULARTESTFRAMEWORK_API void AfterEach(TFunction<void()> Body);

	// Pending node; the inner lambda is not invoked.
	MODULARTESTFRAMEWORK_API void xDescribe(const FString&, TFunction<void()>);

	// Pending case; body is not invoked and the case is omitted from discovery.
	MODULARTESTFRAMEWORK_API void xIt(const FString&, TFunction<void()>);

	// Active MTFEnv for E2E tests; null in pure unit tests.
	MODULARTESTFRAMEWORK_API UMTFEnv* Env() const;

private:
	friend class FModularTestExecutor;

	void PushDescription(const FString& Desc);
	void PopDescription();
	FString GetDescription() const;

	MODULARTESTFRAMEWORK_API virtual bool IsTestComplete_Implementation() override;

	FString TestIdToExecute;
	TArray<FString> Description;
	TArray<TFunction<void()>> BeforeEachStack;
	TArray<TFunction<void()>> AfterEachStack;
	TArray<FString>* DiscoveredPathsOut = nullptr;
	bool bIsDiscoveryMode = false;
	bool bLatentTestComplete = true;

	UPROPERTY(Transient)
	TWeakObjectPtr<UModularTestSuite> BoundSuite;
};
