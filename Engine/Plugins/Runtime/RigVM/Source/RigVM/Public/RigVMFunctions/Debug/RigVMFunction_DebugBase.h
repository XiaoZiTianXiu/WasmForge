// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMStruct.h"
#include "RigVMCore/RigVMDebugDrawSettings.h"
#include "RigVMFunction_DebugBase.generated.h"

/*
 * The base class for all pure debug draw nodes
 */
USTRUCT(meta=(Abstract, Category="Debug", NodeColor = "0.83077 0.846873 0.049707", DocumentationPolicy = "Strict"))
struct FRigVMFunction_DebugBase : public FRigVMStruct
{
	GENERATED_BODY()

	// The debug draw settings for this node
	UPROPERTY(meta = (Input, DetailsOnly, DisplayName = "Draw Settings"))
	FRigVMDebugDrawSettings DebugDrawSettings;
};

/*
 * The base class for all mutable debug draw nodes
 */
USTRUCT(meta=(Abstract, Category="Debug", NodeColor = "0.83077 0.846873 0.049707", DocumentationPolicy = "Strict", Pure))
struct FRigVMFunction_DebugBaseMutable : public FRigVMStructMutable
{
	GENERATED_BODY()

	// The debug draw settings for this node
	UPROPERTY(meta = (Input, DetailsOnly, DisplayName = "Draw Settings"))
	FRigVMDebugDrawSettings DebugDrawSettings;
};
