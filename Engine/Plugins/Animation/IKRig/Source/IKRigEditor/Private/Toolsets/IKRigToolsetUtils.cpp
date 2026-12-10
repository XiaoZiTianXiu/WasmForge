// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolsets/IKRigToolsetUtils.h"

#include "AssetToolsModule.h"
#include "Editor.h"
#include "IAssetTools.h"
#include "IKRigAssetVisibility.h"
#include "IKRigEditor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"
#include "UObject/Package.h"

namespace UE::IKRigEditor::Private::Toolsets
{
	void Raise(const TCHAR* InTool, const FString& InReason)
	{
		UE_LOGF(LogIKRigEditor, Warning, "%ls: %ls", InTool, *InReason);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), InTool, *InReason));
	}

	bool CheckReadable(const UObject* InAsset, const TCHAR* InTool)
	{
		if (InAsset && !IsAssetVisible(InAsset))
		{
			Raise(InTool, GetHiddenAssetsReason({ InAsset->GetPathName() }));
			return false;
		}
		return true;
	}

	bool CheckWritable(const UObject* InAsset, const TCHAR* InTool)
	{
		if (!CheckReadable(InAsset, InTool))
		{
			return false;
		}
		if (!InAsset || InAsset->GetOutermost() == GetTransientPackage())
		{
			return true;
		}
		// a class default object or archetype, a type compiled into the engine, or a cooked package is not an asset a tool may change
		const UPackage* Package = InAsset->GetOutermost();
		if (InAsset->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || Package->HasAnyPackageFlags(PKG_CompiledIn | PKG_Cooked | PKG_FilterEditorOnly))
		{
			Raise(InTool, FString::Printf(TEXT("Cannot change %s: it is not an editable asset."), *InAsset->GetPathName()));
			return false;
		}
		const FString Folder = FPackageName::GetLongPackagePath(Package->GetName());
		if (!FAssetToolsModule::GetModule().Get().AllPassWritableFolderFilter({ Folder }))
		{
			Raise(InTool, FString::Printf(TEXT("Cannot change %s: the folder is not writable."), *InAsset->GetPathName()));
			return false;
		}
		return true;
	}

	UIKRigController* GetIKRigController(UIKRigDefinition* InIKRig, const TCHAR* InTool, bool bInWrite)
	{
		if (!InIKRig)
		{
			Raise(InTool, TEXT("No IK Rig was given."));
			return nullptr;
		}
		if (bInWrite ? !CheckWritable(InIKRig, InTool) : !CheckReadable(InIKRig, InTool))
		{
			return nullptr;
		}
		return UIKRigController::GetController(InIKRig);
	}

	UIKRetargeterController* GetRetargeterController(UIKRetargeter* InRetargeter, const TCHAR* InTool, bool bInWrite)
	{
		if (!InRetargeter)
		{
			Raise(InTool, TEXT("No IK Retargeter was given."));
			return nullptr;
		}
		if (bInWrite ? !CheckWritable(InRetargeter, InTool) : !CheckReadable(InRetargeter, InTool))
		{
			return nullptr;
		}
		return UIKRetargeterController::GetController(InRetargeter);
	}

	UIKRetargetEvaluationSubsystem* GetEvaluationSubsystem(const TCHAR* InTool)
	{
		UIKRetargetEvaluationSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UIKRetargetEvaluationSubsystem>() : nullptr;
		if (!Subsystem)
		{
			Raise(InTool, TEXT("The IK Retarget evaluation subsystem is not available."));
		}
		return Subsystem;
	}
}
