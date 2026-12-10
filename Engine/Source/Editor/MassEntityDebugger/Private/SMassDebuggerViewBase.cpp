// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMassDebuggerViewBase.h"
#include "MassDebuggerModel.h"

//----------------------------------------------------------------------//
// SMassDebuggerViewBase
//----------------------------------------------------------------------//
SMassDebuggerViewBase::~SMassDebuggerViewBase()
{
	if (DebuggerModel)
	{
		DebuggerModel->OnRefreshDelegate.Remove(OnRefreshHandle);
		DebuggerModel->OnProcessorsSelectedDelegate.Remove(OnProcessorsSelectedHandle);
		DebuggerModel->OnArchetypesSelectedDelegate.Remove(OnArchetypesSelectedHandle);
	}
}

void SMassDebuggerViewBase::Initialize(TSharedRef<FMassDebuggerModel> InDebuggerModel)
{
	DebuggerModel = InDebuggerModel;

	OnRefreshHandle = DebuggerModel->OnRefreshDelegate.AddRaw(this, &SMassDebuggerViewBase::OnRefresh);
	OnProcessorsSelectedHandle = DebuggerModel->OnProcessorsSelectedDelegate.AddRaw(this, &SMassDebuggerViewBase::OnProcessorsSelected);
	OnArchetypesSelectedHandle = DebuggerModel->OnArchetypesSelectedDelegate.AddRaw(this, &SMassDebuggerViewBase::OnArchetypesSelected);
}
