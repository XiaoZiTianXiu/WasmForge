// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::Workspace
{
class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

// Status of compilation. Order matters - status is compared by magnitude to indicate severity
enum class ECompileStatus : uint8
{
	Unknown,
	UpToDate,
	Dirty,
	Warning,
	Error,
};

// Result of last asset its compilation. Counts are zero for a handler that reports a status without
// individual messages behind it, so callers should fall back to the status when nothing is counted.
struct FCompilationResult
{
	ECompileStatus Status = ECompileStatus::Unknown;
	int32 NumErrors = 0;
	int32 NumWarnings = 0;

	int32 TotalIssues() const { return NumErrors + NumWarnings; }
};

class IAssetCompilationHandler : public TSharedFromThis<IAssetCompilationHandler>
{
public:
	virtual ~IAssetCompilationHandler() = default;

	// Called to compile an asset from the editor
	virtual void Compile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset) = 0;

	// Called to set the auto compile mode of the asset
	virtual void SetAutoCompile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset, bool bInAutoCompile) {}

	// Called to get the auto compile mode of the asset
	virtual bool GetAutoCompile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const { return false; }

	// Called to get what the asset's last compilation produced
	virtual FCompilationResult GetCompilationResult(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const { return FCompilationResult(); }

	// Called to notify that the compile status of the asset may have changed
	FSimpleDelegate& OnCompileStatusChanged() { return CompileStatusChangedDelegate; }

	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAssetCompiled, TSharedRef<Workspace::IWorkspaceEditor> /*WorkspaceEditor*/, UObject* /*Asset*/);

	// Fires on compilation only, never on an asset merely going dirty.
	static UAFEDITOR_API FOnAssetCompiled& OnAssetCompiled();

private:
	FSimpleDelegate CompileStatusChangedDelegate;
};

}
