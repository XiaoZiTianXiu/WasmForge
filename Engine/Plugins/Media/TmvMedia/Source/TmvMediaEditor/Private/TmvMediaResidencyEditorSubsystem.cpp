// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaResidencyEditorSubsystem.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MediaTexture.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/TmvMediaTextureViewer/STmvMediaTextureViewer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaResidencyEditorSubsystem)

namespace UE::TmvMediaEditor::ResidencySubsystem::Private
{
	TSharedPtr<STmvMediaTextureViewer> GetViewer(const TSharedPtr<SDockTab>& InTab)
	{
		if (!InTab.IsValid())
		{
			return nullptr;
		}

		const TSharedRef<SWidget> Content = InTab->GetContent();
		if (Content->GetType() != TEXT("STmvMediaTextureViewer"))
		{
			return nullptr;
		}
		return StaticCastSharedRef<STmvMediaTextureViewer>(Content);
	}

	/** Null without a Slate application, e.g. in a commandlet. */
	TSharedPtr<SDockTab> FindViewerTab()
	{
		return FSlateApplication::IsInitialized() ? FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(STmvMediaTextureViewer::TabId)) : nullptr;
	}

	TSharedPtr<STmvMediaTextureViewer> FindOpenViewer()
	{
		return GetViewer(FindViewerTab());
	}
}

TArray<FTmvMediaMipBufferInfo> UTmvMediaResidencyEditorSubsystem::ListMipBuffers() const
{
	TArray<FTmvMediaMipBufferInfo> Buffers;
	UE::TmvMediaEditor::Residency::ListMipBuffers(Buffers);
	return Buffers;
}

TArray<FTmvMediaTilePoolInfo> UTmvMediaResidencyEditorSubsystem::ListTilePools() const
{
	TArray<FTmvMediaTilePoolInfo> Pools;
	UE::TmvMediaEditor::Residency::ListTilePools(Pools, /*bInWithSlots*/ false);
	return Pools;
}

FTmvMediaTilePoolInfo UTmvMediaResidencyEditorSubsystem::GetTilePool(int64 PoolId) const
{
	FTmvMediaTilePoolInfo Pool;
	if (!UE::TmvMediaEditor::Residency::FindTilePool(PoolId, /*bInWithSlots*/ true, Pool))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No shared tile pool has id %lld."), PoolId));
	}
	return Pool;
}

FTmvMediaMipBufferOccupancy UTmvMediaResidencyEditorSubsystem::GetMipBufferOccupancy(int64 BufferId) const
{
	using namespace UE::TmvMediaEditor;

	TArray<FTmvMediaMipBufferInfo> Buffers;
	Residency::ListMipBuffers(Buffers);

	const FTmvMediaMipBufferInfo* Buffer = Buffers.FindByPredicate([BufferId](const FTmvMediaMipBufferInfo& InBuffer) { return InBuffer.BufferId == BufferId; });
	if (!Buffer)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No virtualized mip buffer has id %lld."), BufferId));
		return FTmvMediaMipBufferOccupancy();
	}

	FTmvMediaTilePoolInfo Pool;
	if (!Residency::FindTilePool(Buffer->PoolId, /*bInWithSlots*/ true, Pool))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The shared tile pool of mip buffer %lld was released."), BufferId));
		return FTmvMediaMipBufferOccupancy();
	}

	return Residency::ComputeOccupancy(*Buffer, Pool, Buffers);
}

void UTmvMediaResidencyEditorSubsystem::OpenTextureViewer(UMediaTexture* MediaTexture)
{
	using namespace UE::TmvMediaEditor::ResidencySubsystem::Private;

	if (!FSlateApplication::IsInitialized())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The TMV Media Texture Viewer needs the editor's user interface, which isn't running."));
		return;
	}

	const TSharedPtr<STmvMediaTextureViewer> Viewer = GetViewer(FGlobalTabmanager::Get()->TryInvokeTab(FTabId(STmvMediaTextureViewer::TabId)));
	if (!Viewer.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The TMV Media Texture Viewer could not be opened."));
		return;
	}

	if (MediaTexture)
	{
		Viewer->SetMediaTexture(MediaTexture);
	}
}

void UTmvMediaResidencyEditorSubsystem::CloseTextureViewer()
{
	if (const TSharedPtr<SDockTab> Tab = UE::TmvMediaEditor::ResidencySubsystem::Private::FindViewerTab())
	{
		Tab->RequestCloseTab();
	}
}

bool UTmvMediaResidencyEditorSubsystem::IsTextureViewerOpen() const
{
	return UE::TmvMediaEditor::ResidencySubsystem::Private::FindOpenViewer().IsValid();
}

UMediaTexture* UTmvMediaResidencyEditorSubsystem::GetTextureViewerTexture() const
{
	const TSharedPtr<STmvMediaTextureViewer> Viewer = UE::TmvMediaEditor::ResidencySubsystem::Private::FindOpenViewer();
	if (!Viewer.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The TMV Media Texture Viewer isn't open."));
		return nullptr;
	}
	return Viewer->GetMediaTexture();
}
