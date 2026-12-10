// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "RigVMCore/RigVMRegistry.h"

#include "AnimGenController.h"
#include "AnimGenAutoEncoder.h"
#include "AnimGenControl.h"

namespace UE::UAF::AnimGen
{

class FModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
		{
			{ UAnimGenController::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UAnimGenAutoEncoder::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
		};

		static UScriptStruct* const AllowedStructTypes[] =
		{
			FAnimGenControlObject::StaticStruct(),
			FAnimGenControlObjectElement::StaticStruct(),
			FAnimGenControlSchema::StaticStruct(),
			FAnimGenControlSchemaElement::StaticStruct(),
			FAnimGenControlSet::StaticStruct(),
		};
		
		FRigVMRegistry::Get().RegisterObjectTypes(AllowedObjectTypes);
		FRigVMRegistry::Get().RegisterStructTypes(AllowedStructTypes);
	}

	virtual void ShutdownModule() override
	{
	}
};

}

IMPLEMENT_MODULE(UE::UAF::AnimGen::FModule, UAFAnimGen)