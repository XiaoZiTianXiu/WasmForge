// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingUtils.h"

#include "AssetScriptingUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UObject/Script.h"

DEFINE_LOG_CATEGORY(LogMetaHumanAnimatorScripting);

namespace UE::MetaHumanAnimatorScripting::Private
{

void RaiseError(const TCHAR* InCode, const TCHAR* InArgument, const FString& InMessage)
{
	const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), InCode, InArgument, *InMessage);
	if (FFrame::GetThreadLocalTopStackFrame())
	{
		UKismetSystemLibrary::RaiseScriptError(FullMessage);
	}
	else
	{
		// RaiseScriptError is silent without a script frame, which is the case when called from C++.
		UE_LOGF(LogMetaHumanAnimatorScripting, Error, "%ls", *FullMessage);
	}
}

bool ValidateAssetArgument(const UObject* InObject, const TCHAR* InArgument, bool bInForWrite)
{
	if (!InObject)
	{
		RaiseError(ErrorCode::InvalidArgument, InArgument, FString::Printf(TEXT("%s is null."), InArgument));
		return false;
	}

	// Transient objects (e.g. in tests) have no folder, so the permission lists do not apply to them.
	const UObject* Asset = AssetScriptingUtils::GetOwningAsset(InObject);
	if (!Asset)
	{
		return true;
	}

	switch (AssetScriptingUtils::GetAssetAccess(*Asset, bInForWrite))
	{
	case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
	case AssetScriptingUtils::EAssetAccess::NotVisible:
		RaiseError(ErrorCode::NotFound, InArgument, FString::Printf(TEXT("Asset '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
		return false;
	case AssetScriptingUtils::EAssetAccess::ReadOnly:
		RaiseError(ErrorCode::ReadOnly, InArgument, FString::Printf(TEXT("Asset '%s' is read-only."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
		return false;
	default:
		return true;
	}
}

FString GetAssetAccessError(const UObject* InObject, bool bInForWrite)
{
	const UObject* Asset = InObject ? AssetScriptingUtils::GetOwningAsset(InObject) : nullptr;
	if (!Asset)
	{
		return FString();
	}

	switch (AssetScriptingUtils::GetAssetAccess(*Asset, bInForWrite))
	{
	case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
	case AssetScriptingUtils::EAssetAccess::NotVisible:
		return FString::Printf(TEXT("Asset '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset));
	case AssetScriptingUtils::EAssetAccess::ReadOnly:
		return FString::Printf(TEXT("Asset '%s' is read-only."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset));
	default:
		return FString();
	}
}
}
