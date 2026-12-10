// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslDomainBase.h"

class UAnimBlueprint;

namespace UE::GraphDsl::AnimBlueprintDsl
{
	// State recorded across one write so verification can tell new compile errors from old ones.
	struct FAnimBlueprintMutationScratch
	{
		int32 BaselineErrorCount = 0;

		// The domain base reads this member from every scratch type.
		TArray<FString> Warnings;
	};

	/**
	 * The Animation Blueprint dialect: AnimGraph and state machine entries. Every granular edit operation
	 * is left unimplemented, so each Edit rebuilds the written entries; the result always equals a Write.
	 * Graph nodes are identified by object path, which survives an Animation Blueprint compile.
	 */
	class FAnimBlueprintDslDomain final : public TGraphDslDomainBase<UAnimBlueprint, FAnimBlueprintMutationScratch>
	{
	public:
		static FAnimBlueprintDslDomain& Get();

		virtual const FGraphDslDomainInfo& GetInfo() const override;
		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override;
		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) override;
		virtual bool VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError) override;
		virtual bool GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const override;

	protected:
		virtual void OnBeginMutation(UAnimBlueprint* Asset, const FString& Scope) override;

	private:
		FAnimBlueprintDslDomain();

		FGraphDslDomainInfo Info;
	};
}
