// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	RigVMDeveloper.h: Module implementation.
=============================================================================*/

#include "RigVMDeveloperModule.h"
#include "RigVMBlueprintLegacy.h"
#include "RigVMBlueprintCompiler.h"
#include "RigVMModel/RigVMBuildData.h"

DEFINE_LOG_CATEGORY(LogRigVMDeveloper);

namespace UE::RigVM::Private
{
	// Implemented in RigVMCompiler.cpp.
	void UnbindCookCompileDelegates();
}

class FRigVMDeveloperModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FRigVMBlueprintCompiler RigVMBlueprintCompiler;
	static TSharedPtr<FKismetCompilerContext> GetRigVMCompiler(UBlueprint* BP, FCompilerResultsLog& InMessageLog, const FKismetCompilerOptions& InCompileOptions);
};

IMPLEMENT_MODULE(FRigVMDeveloperModule, RigVMDeveloper);

void FRigVMDeveloperModule::StartupModule()
{
	// Register blueprint compiler
	FKismetCompilerContext::RegisterCompilerForBP(URigVMBlueprint::StaticClass(), &FRigVMDeveloperModule::GetRigVMCompiler);
	IKismetCompilerInterface& KismetCompilerModule = FModuleManager::LoadModuleChecked<IKismetCompilerInterface>("KismetCompiler");
	KismetCompilerModule.GetCompilers().Add(&RigVMBlueprintCompiler);
	URigVMBuildData::Get()->SetupRigVMGraphFunctionPointers();
}

void FRigVMDeveloperModule::ShutdownModule()
{
	IKismetCompilerInterface* KismetCompilerModule = FModuleManager::GetModulePtr<IKismetCompilerInterface>("KismetCompiler");
	if (KismetCompilerModule)
	{
		KismetCompilerModule->GetCompilers().Remove(&RigVMBlueprintCompiler);
	}
	URigVMBuildData::TearDownRigVMGraphFunctionPointers();
	UE::RigVM::Private::UnbindCookCompileDelegates();
}

TSharedPtr<FKismetCompilerContext> FRigVMDeveloperModule::GetRigVMCompiler(UBlueprint* BP, FCompilerResultsLog& InMessageLog, const FKismetCompilerOptions& InCompileOptions)
{
	return TSharedPtr<FKismetCompilerContext>(new FRigVMBlueprintCompilerContext(BP, InMessageLog, InCompileOptions));
}
