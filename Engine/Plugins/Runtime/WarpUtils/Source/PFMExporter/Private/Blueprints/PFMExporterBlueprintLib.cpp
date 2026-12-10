// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/PFMExporterBlueprintLib.h"
#include "Blueprints/PFMExporterBlueprintAPIImpl.h"
#include "UObject/Package.h"


UPFMExporterBlueprintLib::UPFMExporterBlueprintLib(class FObjectInitializer const & ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UPFMExporterBlueprintLib::GetAPI(TScriptInterface<IPFMExporterBlueprintAPI>& OutAPI)
{
	static UPFMExporterAPIImpl* Obj = NewObject<UPFMExporterAPIImpl>(GetTransientPackage(), NAME_None, RF_MarkAsRootSet);
	OutAPI = Obj;
}
