// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "Templates/SubclassOf.h"

#include "E2E/MTFOpRegistry.h"

#include "MTFE2ETest.generated.h"

class UMTFEnv;
class UMTFServerRole;
class UMTFClientRole;
class UModularTestSuite;

/** Base for E2E tests. Resolves Env/Server/Client off the suite and forwards to RunTest_E2E. */
UCLASS(Abstract, Blueprintable, BlueprintType, MinimalAPI)
class UMTFE2ETest : public UModularTest
{
	GENERATED_BODY()

public:
	/** Test entry. Env+Server non-null. Client is Client(0) when topology has >=1 client, else nullptr. */
	UFUNCTION(BlueprintNativeEvent, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void RunTest_E2E(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client);

	/** Setup phase entry. Env+Server pre-validated; Client is Client(0) when topology has >=1 client. */
	UFUNCTION(BlueprintNativeEvent, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void Setup_E2E(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client);

	/** Polled by the runner until true. Same pre-validated args as Setup_E2E. */
	UFUNCTION(BlueprintNativeEvent, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool IsSetupComplete_E2E(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client);

	/** Teardown phase entry. Same pre-validated args as Setup_E2E. */
	UFUNCTION(BlueprintNativeEvent, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void Teardown_E2E(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client);

	/** Polled by the runner until true. Same pre-validated args as Setup_E2E. */
	UFUNCTION(BlueprintNativeEvent, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool IsTeardownComplete_E2E(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client);

	MODULARTESTFRAMEWORK_API virtual void RunTest_Implementation(UModularTestSuite* Suite) override final;
	MODULARTESTFRAMEWORK_API virtual void Setup_Implementation(UModularTestSuite* Suite) override final;
	MODULARTESTFRAMEWORK_API virtual bool IsSetupComplete_Implementation() override final;
	MODULARTESTFRAMEWORK_API virtual void Teardown_Implementation(UModularTestSuite* Suite) override final;
	MODULARTESTFRAMEWORK_API virtual bool IsTeardownComplete_Implementation() override final;

	/** Server ops handler by class. Flags fatal failure and returns null on missing. BP/Verse/Python entry. */
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E", meta = (DeterminesOutputType = "HandlerClass"))
	MODULARTESTFRAMEWORK_API UMTFServerOpHandler* RequireServerOpsByClass(UMTFServerRole* Server, TSubclassOf<UMTFServerOpHandler> HandlerClass);

	/** Client ops handler by class. Flags fatal failure and returns null on missing. BP/Verse/Python entry. */
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E", meta = (DeterminesOutputType = "HandlerClass"))
	MODULARTESTFRAMEWORK_API UMTFClientOpHandler* RequireClientOpsByClass(UMTFClientRole* Client, TSubclassOf<UMTFClientOpHandler> HandlerClass);

	template <typename THandler>
	THandler* RequireServerOps(UMTFServerRole* Server)
	{
		return Cast<THandler>(RequireServerOpsByClass(Server, THandler::StaticClass()));
	}

	template <typename THandler>
	THandler* RequireClientOps(UMTFClientRole* Client)
	{
		return Cast<THandler>(RequireClientOpsByClass(Client, THandler::StaticClass()));
	}

private:
	// IsSetupComplete / IsTeardownComplete have no Suite arg; Setup caches Env here so those phases can reach Server/Client.
	UPROPERTY(Transient)
	TObjectPtr<UMTFEnv> ResolvedEnv;
};
