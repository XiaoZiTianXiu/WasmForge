// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMModel/RigVMNode.h"
#include "RigVMRerouteNode.generated.h"

#define UE_API RIGVMDEVELOPER_API

/**
 * A reroute node is used to visually improve the 
 * data flow within a Graph. Reroutes are purely 
 * cosmetic and have no impact on the resulting
 * VM whatsoever. Reroutes can furthermore be
 * displayed as full nodes or as small circles.
 */
UCLASS(MinimalAPI, BlueprintType)
class URigVMRerouteNode : public URigVMNode
{
	GENERATED_BODY()

public:

	// Default constructor
	UE_API URigVMRerouteNode();

	// Override of node title
	UE_API virtual FString GetNodeTitle() const override;

	UE_API virtual FLinearColor GetNodeColor() const override;

	UE_API virtual FText GetToolTipText() const override;

	// Has no source connections
	UE_API bool IsLiteral() const;
	
	virtual bool IsPure() const override { return true; }

private:

	static const inline TCHAR* RerouteName = TEXT("Reroute");
	static const inline TCHAR* ValueName = TEXT("Value");

	friend class URigVMController;
	friend class URigVMCompiler;
	friend class FRigVMParserAST;
	friend class FRigVMDeveloperModule;
	friend class URigVMPin;
};

#undef UE_API
