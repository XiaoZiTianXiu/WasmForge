// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShaderAuditEditorSubsystem.h"

#include "Features/IModularFeatures.h"
#include "IShaderAuditExtension.h"
#include "Misc/Paths.h"
#include "ShaderAuditUtils.h"
#include "ShaderCodeLibrary.h"
#include "UObject/Script.h"

#define LOCTEXT_NAMESPACE "ShaderAuditEditorSubsystem"

/** Forwards session loads from ShaderAuditCore, including loads started by the Shader Audit tab, to the subsystem. */
class FShaderAuditSubsystemExtension : public IShaderAuditExtension
{
public:
	explicit FShaderAuditSubsystemExtension(UShaderAuditEditorSubsystem& InOwner)
		: Owner(&InOwner)
	{
	}

	virtual FName GetExtensionId() const override
	{
		return FName("ShaderAuditEditorSubsystem");
	}

	virtual FText GetDisplayName() const override
	{
		return LOCTEXT("ExtensionDisplayName", "Shader Audit Editor Subsystem");
	}

	virtual TArray<FShaderAuditExtensionContribution> GetContributions() const override
	{
		return {};
	}

	virtual void OnSessionLoaded(TSharedPtr<FShaderAuditSession> Session) override
	{
		if (Session.IsValid() && Owner.IsValid())
		{
			Owner->HandleSessionLoaded(Session->SessionId);
		}
	}

private:
	TWeakObjectPtr<UShaderAuditEditorSubsystem> Owner;
};

namespace UE::ShaderAudit::Private
{
	TSharedPtr<FShaderAuditSession> FindSessionOrReport(int32 SessionId)
	{
		TSharedPtr<FShaderAuditSession> Session = FShaderAuditSession::FindSession(SessionId);
		if (!Session.IsValid())
		{
			FFrame::KismetExecutionMessage(*FString::Printf(TEXT("No Shader Audit session has id %d. Use list_sessions() to see the loaded sessions."), SessionId), ELogVerbosity::Error);
		}
		return Session;
	}

	FShaderAuditSessionSummary MakeSessionSummary(const FShaderAuditSession& Session)
	{
		FShaderAuditSessionSummary Summary;
		Summary.SessionId = Session.SessionId;
		Summary.SessionName = Session.SessionName;
		Summary.Filename = Session.Filename;
		Summary.NumShkEntries = Session.StableShaderKeyAndValueArray.Num();
		Summary.NumUniqueShaders = Session.UniqueShaders.Num();
		Summary.NumMaterials = Session.UniqueMaterials.Num();
		// The bytecode database exists whenever archives were found, even if none of them imported.
		Summary.NumBytecodeArchives = Session.GetBytecodeArchiveCount();
		Summary.bHasBytecode = Summary.NumBytecodeArchives > 0;
		return Summary;
	}
}

void UShaderAuditEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	UEditorSubsystem::Initialize(Collection);

	Extension = MakeShared<FShaderAuditSubsystemExtension>(*this);
	IModularFeatures::Get().RegisterModularFeature(IShaderAuditExtension::FeatureName, Extension.Get());
}

void UShaderAuditEditorSubsystem::Deinitialize()
{
	if (Extension.IsValid())
	{
		IModularFeatures::Get().UnregisterModularFeature(IShaderAuditExtension::FeatureName, Extension.Get());
		Extension.Reset();
	}
	if (PendingBroadcastHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PendingBroadcastHandle);
		PendingBroadcastHandle.Reset();
	}

	UEditorSubsystem::Deinitialize();
}

const TArray<TSharedPtr<FShaderAuditSession>>& UShaderAuditEditorSubsystem::GetSessions() const
{
	return FShaderAuditSession::GetSessions();
}

FOnShaderSHKFileLoaded& UShaderAuditEditorSubsystem::OnSessionLoaded()
{
	return OnSessionLoadedDelegate;
}

void UShaderAuditEditorSubsystem::HandleSessionLoaded(int32 SessionId)
{
	// The core notifies extensions before the loader adds the session to the global list, so
	// listeners that look the session up by id have to wait a tick.
	PendingLoadedSessionIds.AddUnique(SessionId);
	if (PendingBroadcastHandle.IsValid())
	{
		return;
	}

	PendingBroadcastHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		PendingBroadcastHandle.Reset();
		const TArray<int32> LoadedSessionIds = MoveTemp(PendingLoadedSessionIds);
		OnSessionLoadedDelegate.Broadcast();
		for (int32 LoadedSessionId : LoadedSessionIds)
		{
			// A session can be closed between its load and this tick.
			if (FShaderAuditSession::FindSession(LoadedSessionId).IsValid())
			{
				OnShaderAuditSessionLoaded.Broadcast(LoadedSessionId);
			}
		}
		return false;
	}));
}

TArray<FShaderAuditSessionSummary> UShaderAuditEditorSubsystem::ListSessions() const
{
	TArray<FShaderAuditSessionSummary> Summaries;
	for (const TSharedPtr<FShaderAuditSession>& Session : FShaderAuditSession::GetSessions())
	{
		if (Session.IsValid())
		{
			Summaries.Add(UE::ShaderAudit::Private::MakeSessionSummary(*Session));
		}
	}
	return Summaries;
}

TArray<FShaderAuditSessionSummary> UShaderAuditEditorSubsystem::LoadSession(const FString& ShkPath, bool bLoadBytecode)
{
	TArray<FShaderAuditSessionSummary> Summaries;
	if (!FPaths::FileExists(ShkPath))
	{
		FFrame::KismetExecutionMessage(*FString::Printf(TEXT("SHK file '%s' does not exist."), *ShkPath), ELogVerbosity::Error);
		return Summaries;
	}

	const TArray<FString> ShkFiles = FSessionFileInventory::FindSHKSiblings(ShkPath);
	FSessionFileInventory Inventory = FSessionFileInventory::Gather(ShkFiles, /*bShowProgress*/ false);
	if (!bLoadBytecode)
	{
		Inventory.BytecodeFiles.Reset();
		Inventory.BytecodeTotalBytes = 0;
	}

	const TArray<TSharedPtr<FShaderAuditSession>> NewSessions = FShaderAuditSession::LoadFromInventory(Inventory);
	if (NewSessions.IsEmpty())
	{
		FFrame::KismetExecutionMessage(*FString::Printf(TEXT("Failed to load a Shader Audit session from '%s'. See the Output Log."), *ShkPath), ELogVerbosity::Error);
		return Summaries;
	}

	FShaderAuditSession::GetSessions().Append(NewSessions);
	for (const TSharedPtr<FShaderAuditSession>& Session : NewSessions)
	{
		Summaries.Add(UE::ShaderAudit::Private::MakeSessionSummary(*Session));
	}
	return Summaries;
}

bool UShaderAuditEditorSubsystem::CloseSession(int32 SessionId)
{
	if (!FShaderAuditSession::CloseSession(SessionId))
	{
		return false;
	}
	// The Shader Audit tab rebuilds its session list from this delegate.
	OnSessionLoadedDelegate.Broadcast();
	return true;
}

FShaderAuditShaderTable UShaderAuditEditorSubsystem::GetShaderTable(int32 SessionId) const
{
	FShaderAuditShaderTable Table;
	const TSharedPtr<FShaderAuditSession> Session = UE::ShaderAudit::Private::FindSessionOrReport(SessionId);
	if (!Session.IsValid())
	{
		return Table;
	}

	const int32 NumRows = Session->StableShaderKeyAndValueArray.Num();
	Table.MaterialPath.Reserve(NumRows);
	Table.MaterialClass.Reserve(NumRows);
	Table.ShaderType.Reserve(NumRows);
	Table.VertexFactoryType.Reserve(NumRows);
	Table.Frequency.Reserve(NumRows);
	Table.PermutationId.Reserve(NumRows);
	Table.OutputHash.Reserve(NumRows);
	Table.RefCount.Reserve(NumRows);
	Table.CompressedSize.Reserve(NumRows);
	Table.UncompressedSize.Reserve(NumRows);

	const bool bHasBytecode = Session->GetBytecodeArchiveCount() > 0;
	const int64 NoBytecodeSize = bHasBytecode ? -1 : 0;

	for (int32 RowIndex = 0; RowIndex < NumRows; ++RowIndex)
	{
		const FStableShaderKeyAndValue& Entry = Session->StableShaderKeyAndValueArray[RowIndex];

		const int32 MaterialIndex = Session->EntryMaterialIndex.IsValidIndex(RowIndex) ? Session->EntryMaterialIndex[RowIndex] : INDEX_NONE;
		if (Session->UniqueMaterials.IsValidIndex(MaterialIndex))
		{
			Table.MaterialPath.Add(Session->UniqueMaterials[MaterialIndex].Path);
			Table.MaterialClass.Add(FName(Session->UniqueMaterials[MaterialIndex].ClassName));
		}
		else
		{
			Table.MaterialPath.AddDefaulted();
			Table.MaterialClass.AddDefaulted();
		}

		Table.ShaderType.Add(Entry.ShaderType);
		Table.VertexFactoryType.Add(Entry.VFType);
		Table.Frequency.Add(Entry.TargetFrequency);
		Table.PermutationId.Add(Entry.PermutationId);
		Table.OutputHash.Add(Entry.OutputHash.ToString());
		Table.RefCount.Add(Session->GetHashRefCount(Entry.OutputHash));

		uint8 Frequency = 0;
		uint32 CompressedSize = 0;
		uint32 UncompressedSize = 0;
		if (Session->GetShaderBytecodeInfo(Entry.OutputHash, Frequency, CompressedSize, UncompressedSize))
		{
			Table.CompressedSize.Add(CompressedSize);
			Table.UncompressedSize.Add(UncompressedSize);
		}
		else
		{
			Table.CompressedSize.Add(NoBytecodeSize);
			Table.UncompressedSize.Add(NoBytecodeSize);
		}
	}
	return Table;
}

FShaderAuditMaterialHierarchy UShaderAuditEditorSubsystem::GetMaterialHierarchy(int32 SessionId)
{
	FShaderAuditMaterialHierarchy Hierarchy;
	const TSharedPtr<FShaderAuditSession> Session = UE::ShaderAudit::Private::FindSessionOrReport(SessionId);
	if (!Session.IsValid())
	{
		return Hierarchy;
	}

	// Resolve through the session so sub-object assets (e.g. item wrap materials) map to their outer package the same way the tab maps them.
	if (!Session->HasMaterialHierarchy())
	{
		const UE::ShaderAudit::Utils::FMaterialParentMapResult MapResult = UE::ShaderAudit::Utils::BuildMaterialParentMap();
		TMap<FString, FString> ParentMap;
		ParentMap.Reserve(MapResult.Pairs.Num());
		for (const UE::ShaderAudit::Utils::FMaterialParentEntry& Entry : MapResult.Pairs)
		{
			ParentMap.Add(Entry.Child, Entry.Parent);
		}
		Session->SetupMaterialParents(ParentMap);
	}

	for (const FShaderAuditSession::FUniqueMaterial& Material : Session->UniqueMaterials)
	{
		if (Session->MaterialPackages.IsValidIndex(Material.PackageIndex))
		{
			Hierarchy.MaterialPackage.Add(Material.Path, Session->MaterialPackages[Material.PackageIndex].PackagePath);
		}
	}
	for (const FShaderAuditSession::FMaterialPackage& Package : Session->MaterialPackages)
	{
		if (Session->MaterialPackages.IsValidIndex(Package.ParentIndex))
		{
			Hierarchy.ParentPackage.Add(Package.PackagePath, Session->MaterialPackages[Package.ParentIndex].PackagePath);
		}
	}
	return Hierarchy;
}

#undef LOCTEXT_NAMESPACE
