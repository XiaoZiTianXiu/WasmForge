// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "RigEditor/IKRigController.h"
#include "Retargeter/IKRetargetOps.h"
#include "Rig/Solvers/IKRigSolverBase.h"

class UIKRetargetEvaluationSubsystem;

// Shared by the IK Rig and IK Retargeter AI toolsets (Public/Toolsets): the checks each tool makes before it calls the function it wraps.
namespace UE::IKRigEditor::Private::Toolsets
{
	/** Refuses a tool call: logs a warning for native callers and raises "<Tool>: <Reason>" as a script error. */
	void Raise(const TCHAR* InTool, const FString& InReason);

	/** False, after refusing the call, if a script may not read InAsset (see IsAssetVisible). A null asset passes: the wrapped function decides. */
	bool CheckReadable(const UObject* InAsset, const TCHAR* InTool);

	/** False, after refusing the call, if a script may not read InAsset or its folder is not writable. A null asset or one in the transient package passes. */
	bool CheckWritable(const UObject* InAsset, const TCHAR* InTool);

	/** The controller of InIKRig, or null after refusing the call if there is no IK Rig or it cannot be read (or, with bInWrite, changed). */
	UIKRigController* GetIKRigController(UIKRigDefinition* InIKRig, const TCHAR* InTool, bool bInWrite);

	/** The controller of InRetargeter, or null after refusing the call if there is no retargeter or it cannot be read (or, with bInWrite, changed). */
	UIKRetargeterController* GetRetargeterController(UIKRetargeter* InRetargeter, const TCHAR* InTool, bool bInWrite);

	/** The editor's IK Retarget evaluation subsystem, or null after refusing the call if the editor has none. */
	UIKRetargetEvaluationSubsystem* GetEvaluationSubsystem(const TCHAR* InTool);

	/** The controller of the op named InOpName, or null after refusing the call if there is no such op or it is not of type T. */
	template<typename T>
	T* GetOpController(UIKRetargeter* InRetargeter, const FName InOpName, const TCHAR* InOpDisplayName, const TCHAR* InTool, bool bInWrite)
	{
		UIKRetargeterController* Controller = GetRetargeterController(InRetargeter, InTool, bInWrite);
		if (!Controller)
		{
			return nullptr;
		}
		const int32 OpIndex = Controller->GetIndexOfOpByName(InOpName);
		if (OpIndex == INDEX_NONE)
		{
			Raise(InTool, FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
			return nullptr;
		}
		T* OpController = Cast<T>(Controller->GetOpController(OpIndex));
		if (!OpController)
		{
			Raise(InTool, FString::Printf(TEXT("The op %s is not a %s op (it is %s)."), *InOpName.ToString(), InOpDisplayName, *Controller->GetOpTypeByName(InOpName)));
			return nullptr;
		}
		return OpController;
	}

	/** The controller of the solver at InSolverIndex, or null after refusing the call if there is no solver there or it is not of type T. */
	template<typename T>
	T* GetSolverController(UIKRigDefinition* InIKRig, const int32 InSolverIndex, const TCHAR* InSolverDisplayName, const TCHAR* InTool, bool bInWrite)
	{
		UIKRigController* Controller = GetIKRigController(InIKRig, InTool, bInWrite);
		if (!Controller)
		{
			return nullptr;
		}
		if (InSolverIndex < 0 || InSolverIndex >= Controller->GetNumSolvers())
		{
			Raise(InTool, FString::Printf(TEXT("Solver does not exist at index %d."), InSolverIndex));
			return nullptr;
		}
		T* SolverController = Cast<T>(Controller->GetSolverController(InSolverIndex));
		if (!SolverController)
		{
			Raise(InTool, FString::Printf(TEXT("The solver at index %d is not a %s solver (it is %s)."), InSolverIndex, InSolverDisplayName, *Controller->GetSolverType(InSolverIndex)));
			return nullptr;
		}
		return SolverController;
	}
}
