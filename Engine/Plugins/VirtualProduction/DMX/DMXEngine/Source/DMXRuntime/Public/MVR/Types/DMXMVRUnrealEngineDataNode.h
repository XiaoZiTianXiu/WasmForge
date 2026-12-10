// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DMXMVRUnrealEngineDataNode.generated.h"

class FXmlNode;


/** 
 * This node contains a collection of data specified by the provider application.
 * UE sepecific: Used to add UE specific meta data
 */
UCLASS()
class DMXRUNTIME_API UDMXMVRUnrealEngineDataNode
	: public UObject
{
	GENERATED_BODY()

public:
	/** Creates a DMX Xml Node as per MVR standard in parent, or logs warnings if no compliant Node can be created. */
	void CreateXmlNodeInParent(FXmlNode& ParentNode) const;

	/** The Provider Name when the Data node is provided by Unreal Engine */
	static constexpr TCHAR ProviderNameUnrealEngine[] = TEXT("UnrealEngine");
};
