// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "E2E/MTFOpRegistry.h"
#include "E2EAcceptanceTests.h"

#include "MTFAcc_EditorOpHandler.generated.h"

UCLASS()
class UMTFAcc_EditorOpHandler_TestOps : public UMTFEditorOpHandler
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	int32 DoubleValue(int32 Value) const;
};

UCLASS()
class UMTFAcc_EditorOpHandler_GetOps : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_PersistentEditorOps : public UMTFEditorOpHandler
{
	GENERATED_BODY()

public:
	virtual bool ShouldPersistPerSuite() const override { return true; }
};

UCLASS(Abstract)
class UMTFAcc_AbstractEditorOps : public UMTFEditorOpHandler
{
	GENERATED_BODY()
};

UCLASS()
class UMTFAcc_EditorOpHandler_AbstractRejected : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_EditorOpHandler_ClearHandlers : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};
