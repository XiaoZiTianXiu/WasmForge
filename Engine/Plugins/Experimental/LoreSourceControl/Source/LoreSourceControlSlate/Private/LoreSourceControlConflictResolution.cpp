// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlConflictResolution.h"
#include "Misc/Paths.h"

class FLoreSourceControlConflictResolutionDummyController : public ILoreSourceControlConflictResolutionController
{
public:
	FLoreSourceControlConflictResolutionDummyController()
	{
		FString ProjectDir = GetProjectDir();
		FString ContentDir = GetContentDir();

		TSharedPtr<FLoreSourceControlConflictData> Conflict1 = MakeShared<FLoreSourceControlConflictData>();
		Conflict1->FileName = ContentDir / TEXT("DirtTexture.uasset");
		Conflict1->Mine.ThumbFileName = FString();
		Conflict1->Mine.UserName = TEXT("My Name");
		Conflict1->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict1->Mine.AssetName = TEXT("Dirt Texture");
		Conflict1->Mine.AssetClass = TEXT("BaseTexture");
		Conflict1->Mine.AssetColor = FLinearColor(FColor(192, 64, 64));
		Conflict1->Mine.RevisionId = FString();
		Conflict1->Mine.RevisionSequence = 0;
		Conflict1->Mine.RevisionDescription = FString();
		Conflict1->Mine.Size = 3779 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-04-27T13:01:16+0000"), Conflict1->Mine.DateModified);
		Conflict1->Mine.Tags.Add(TEXT("Material Domain"), TEXT("DeferredDecal"));
		Conflict1->Mine.Tags.Add(TEXT("Blend Mode"), TEXT("Opaque"));
		Conflict1->Mine.Tags.Add(TEXT("Shading Model"), TEXT("None"));
		Conflict1->Mine.Tags.Add(TEXT("Example Same Both Key"), TEXT("Dummy"));
		Conflict1->Mine.Tags.Add(TEXT("Example Mine Only Key"), TEXT("Only set in mine"));
		Conflict1->Theirs.ThumbFileName = FString();
		Conflict1->Theirs.UserName = TEXT("Ken Adams");
		Conflict1->Theirs.UserId = TEXT("a22c1d43-67c1-4e17-addd-6ef8695715bc");
		Conflict1->Theirs.AssetName = TEXT("Dirt Texture");
		Conflict1->Theirs.AssetClass = TEXT("BaseTexture");
		Conflict1->Theirs.AssetColor = FLinearColor(FColor(192, 64, 64));
		Conflict1->Theirs.RevisionId = FString(TEXT("102"));
		Conflict1->Theirs.RevisionSequence = 102;
		Conflict1->Theirs.RevisionDescription = FString("Modified texture because I did not like the other one.");
		Conflict1->Theirs.Size = 4012 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-04-27T16:16:16+0000"), Conflict1->Theirs.DateModified);
		Conflict1->Theirs.Tags.Add(TEXT("Material Domain"), TEXT("Surface"));
		Conflict1->Theirs.Tags.Add(TEXT("Blend Mode"), TEXT("Transulescent"));
		Conflict1->Theirs.Tags.Add(TEXT("Shading Model"), TEXT("DefaultLit"));
		Conflict1->Theirs.Tags.Add(TEXT("Example Same Both Key"), TEXT("Dummy"));
		Conflict1->Theirs.Tags.Add(TEXT("Example Theirs Only Key"), TEXT("Only set in theirs"));
		Conflicts.Add(Conflict1);

		TSharedPtr<FLoreSourceControlConflictData> Conflict2 = MakeShared<FLoreSourceControlConflictData>();
		Conflict2->FileName = ContentDir / TEXT("RockTexture.uasset");
		Conflict2->Mine.ThumbFileName = FString();
		Conflict2->Mine.UserName = TEXT("My Name");
		Conflict2->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict2->Mine.AssetName = TEXT("Cliff D 02");
		Conflict2->Mine.AssetClass = TEXT("BaseTexture");
		Conflict2->Mine.AssetColor = FLinearColor(FColor(192, 64, 64));
		Conflict2->Mine.RevisionId = FString();
		Conflict2->Mine.RevisionSequence = 0;
		Conflict2->Mine.RevisionDescription = FString();
		Conflict2->Mine.Size = 4 * 1024 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-04-27T12:34:16+0000"), Conflict2->Mine.DateModified);
		Conflict2->Theirs.ThumbFileName = FString();
		Conflict2->Theirs.UserName = TEXT("Regina Phalange");
		Conflict2->Theirs.UserId = TEXT("a16b3654-eacc-4a06-9b50-aa506aa2aeb7");
		Conflict2->Theirs.AssetName = TEXT("Cliff D 02");
		Conflict2->Theirs.AssetClass = TEXT("BaseTexture");
		Conflict2->Theirs.AssetColor = FLinearColor(FColor(192, 64, 64));
		Conflict2->Theirs.RevisionId = FString(TEXT("99"));
		Conflict2->Theirs.RevisionSequence = 99;
		Conflict2->Theirs.RevisionDescription = FString("The rock texture needed to be more rocky so I changed it.");
		Conflict2->Theirs.Size = 4 * 1024 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-04-26T17:59:16+0000"), Conflict2->Theirs.DateModified);
		Conflicts.Add(Conflict2);

		TSharedPtr<FLoreSourceControlConflictData> Conflict3 = MakeShared<FLoreSourceControlConflictData>();
		Conflict3->FileName = ProjectDir / TEXT("MyScript.verse");
		Conflict3->Mine.ThumbFileName = FString();
		Conflict3->Mine.UserName = TEXT("My Name");
		Conflict3->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict3->Mine.AssetName = TEXT("MyScript.verse");
		Conflict3->Mine.AssetClass = FString();
		Conflict3->Mine.AssetColor = FLinearColor::White;
		Conflict3->Mine.RevisionId = FString();
		Conflict3->Mine.RevisionSequence = 0;
		Conflict3->Mine.RevisionDescription = FString();
		Conflict3->Mine.Size = 63 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-05-21T13:01:16+0000"), Conflict3->Mine.DateModified);
		Conflict3->Theirs.ThumbFileName = FString();
		Conflict3->Theirs.UserName = TEXT("Ken Adams");
		Conflict3->Theirs.UserId = TEXT("a22c1d43-67c1-4e17-addd-6ef8695715bc");
		Conflict3->Theirs.AssetName = TEXT("MyScript.verse");
		Conflict3->Theirs.AssetClass = FString();
		Conflict3->Theirs.AssetColor = FLinearColor::White;
		Conflict3->Theirs.RevisionId = FString(TEXT("104"));
		Conflict3->Theirs.RevisionSequence = 104;
		Conflict3->Theirs.RevisionDescription = FString("Fixed compile error in Verse script.");
		Conflict3->Theirs.Size = 65 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-05-22T16:16:16+0000"), Conflict3->Theirs.DateModified);
		Conflict3->ResolveState = EConflictResolveState::AutoMerge;
		Conflict3->bMergeable = true;
		Conflicts.Add(Conflict3);

		TSharedPtr<FLoreSourceControlConflictData> Conflict4 = MakeShared<FLoreSourceControlConflictData>();
		Conflict4->FileName = ProjectDir / TEXT("NewScript.verse");
		Conflict4->Mine.ThumbFileName = FString();
		Conflict4->Mine.UserName = TEXT("My Name");
		Conflict4->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict4->Mine.AssetName = TEXT("NewScript.verse");
		Conflict4->Mine.AssetClass = FString();
		Conflict4->Mine.AssetColor = FLinearColor::White;
		Conflict4->Mine.RevisionId = FString();
		Conflict4->Mine.RevisionSequence = 0;
		Conflict4->Mine.RevisionDescription = FString();
		Conflict4->Mine.Size = 125 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-06-21T13:01:16+0000"), Conflict4->Mine.DateModified);
		Conflict4->Theirs.ThumbFileName = FString();
		Conflict4->Theirs.UserName = TEXT("Regina Phalange");
		Conflict4->Theirs.UserId = TEXT("a16b3654-eacc-4a06-9b50-aa506aa2aeb7");
		Conflict4->Theirs.AssetName = TEXT("NewScript.verse");
		Conflict4->Theirs.AssetClass = FString();
		Conflict4->Theirs.AssetColor = FLinearColor::White;
		Conflict4->Theirs.RevisionId = FString(TEXT("105"));
		Conflict4->Theirs.RevisionSequence = 105;
		Conflict4->Theirs.RevisionDescription = FString("Introduced awesome function.");
		Conflict4->Theirs.Size = 167 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-06-22T16:16:16+0000"), Conflict4->Theirs.DateModified);
		Conflict4->bMergeable = true;
		Conflicts.Add(Conflict4);

		TSharedPtr<FLoreSourceControlConflictData> Conflict5 = MakeShared<FLoreSourceControlConflictData>();
		Conflict5->FileName = ContentDir / TEXT("BlackMaterial.uasset");
		Conflict5->Mine.ThumbFileName = FString();
		Conflict5->Mine.UserName = TEXT("My Name");
		Conflict5->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict5->Mine.AssetName = TEXT("BlackMaterial.uasset");
		Conflict5->Mine.AssetClass = TEXT("Material");
		Conflict5->Mine.AssetColor = FLinearColor(FColor(64, 192, 64));
		Conflict5->Mine.RevisionId = FString();
		Conflict5->Mine.RevisionSequence = 0;
		Conflict5->Mine.RevisionDescription = FString();
		Conflict5->Mine.Size = 67 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-07-18T55:01:16+0000"), Conflict5->Mine.DateModified);
		Conflict5->Theirs.ThumbFileName = FString();
		Conflict5->Theirs.UserName = TEXT("Ken Adams");
		Conflict5->Theirs.UserId = TEXT("a22c1d43-67c1-4e17-addd-6ef8695715bc");
		Conflict5->Theirs.AssetName = FString();
		Conflict5->Theirs.AssetClass = FString();
		Conflict5->Theirs.AssetColor = FLinearColor::White;
		Conflict5->Theirs.RevisionId = FString(TEXT("107"));
		Conflict5->Theirs.RevisionSequence = 107;
		Conflict5->Theirs.RevisionDescription = FString("Removed BlackMaterial from project.");
		Conflict5->Theirs.Size = 0;
		FDateTime::ParseIso8601(TEXT("2023-09-07T22:16:16+0000"), Conflict5->Theirs.DateModified);
		Conflict5->Theirs.bDeleted = true;
		Conflicts.Add(Conflict5);

		TSharedPtr<FLoreSourceControlConflictData> Conflict6 = MakeShared<FLoreSourceControlConflictData>();
		Conflict6->FileName = ContentDir / TEXT("BlackMaterial.uasset");
		Conflict6->Mine.ThumbFileName = FString();
		Conflict6->Mine.UserName = TEXT("My Name");
		Conflict6->Mine.UserId = TEXT("43f6c54a-ece1-46d4-8db5-8c431241e68f");
		Conflict6->Mine.AssetName = FString();
		Conflict6->Mine.AssetClass = FString();
		Conflict6->Mine.AssetColor = FLinearColor::White;
		Conflict6->Mine.RevisionId = FString();
		Conflict6->Mine.RevisionSequence = 0;
		Conflict6->Mine.RevisionDescription = FString();
		Conflict6->Mine.Size = 0;
		FDateTime::ParseIso8601(TEXT("2023-07-18T55:01:16+0000"), Conflict6->Mine.DateModified);
		Conflict6->Mine.bDeleted = true;
		Conflict6->Theirs.ThumbFileName = FString();
		Conflict6->Theirs.UserName = TEXT("Ken Adams");
		Conflict6->Theirs.UserId = TEXT("a22c1d43-67c1-4e17-addd-6ef8695715bc");
		Conflict6->Theirs.AssetName = TEXT("BlackMaterial.uasset");
		Conflict6->Theirs.AssetClass = TEXT("Material");
		Conflict6->Theirs.AssetColor = FLinearColor(FColor(64, 192, 64));
		Conflict6->Theirs.RevisionId = FString(TEXT("108"));
		Conflict6->Theirs.RevisionSequence = 108;
		Conflict6->Theirs.RevisionDescription = FString("Bringing BlackMaterial back - it's great.");
		Conflict6->Theirs.Size = 67 * 1024;
		FDateTime::ParseIso8601(TEXT("2023-09-07T22:16:16+0000"), Conflict6->Theirs.DateModified);
		Conflicts.Add(Conflict6);
	}

public:
	virtual void Refresh() override
	{
		OnSourceControlConflictsChanged.Broadcast(Conflicts);
	}

	virtual void Confirm(const FLoreSourceControlConflictsOperationCompleted& InOperationCompleteDelegate /* = FLoreSourceControlConflictsOperationCompleted() */) override
	{
		InOperationCompleteDelegate.ExecuteIfBound(EConflictOperationResult::Failed);
	}

	virtual bool Resolve(const TArray<FString>& InFilesMine, const TArray<FString>& InFilesTheirs, bool bInteractive /* = true */) override
	{
		return false;
	}

	virtual bool Diff(const FString& File) override
	{
		return false;
	}

	virtual bool FocusViewport(const FString& File) override
	{
		return false;
	}

	virtual bool FocusContentBrowser(const FString& File) override
	{
		return false;
	}

	virtual bool FocusReferenceViewer(const FString& File) override
	{
		return false;
	}

	virtual bool FocusVisualStudioCode(const FString& File) override
	{
		return false;
	}

	virtual bool MergeVisualStudioCode(const FString& File) override
	{
		return false;
	}

	virtual bool ShowConfirmModal() override
	{
		return true;
	}

	virtual bool IsDiffable(const FString& File) override
	{
		return false;
	}

	virtual bool IsFocusableInViewport(const FString& File) override
	{
		return true;
	}

	virtual bool IsFocusableInContentBrowser(const FString& File) override
	{
		return true;
	}

	virtual bool IsFocusableInReferenceViewer(const FString& File) override
	{
		return true;
	}

	virtual int32 GetNumConflictsUpcoming() override
	{
		return 0;
	}

public:
	virtual FDelegateHandle RegisterSourceControlConflictsChanged(const FLoreSourceControlConflictsChanged::FDelegate& SourceControlConflictsChanged) override
	{
		return OnSourceControlConflictsChanged.Add(SourceControlConflictsChanged);
	}

	virtual void UnregisterSourceControlConflictsChanged(FDelegateHandle Handle)
	{
		OnSourceControlConflictsChanged.Remove(Handle);
	}

private:
	FString GetProjectDir() const
	{
		FString Root = FPaths::RootDir();
		return Root / TEXT("Engine") / TEXT("Plugins") / TEXT("Experimental") / TEXT("LoreSourceControl");
	}

	FString GetContentDir() const
	{
		return GetProjectDir() / TEXT("Content");
	}

private:
	/** The list of dummy conflicts */
	TArray<TSharedPtr<FLoreSourceControlConflictData>> Conflicts;

	/** For notifying when the conflict data is changed */
	FLoreSourceControlConflictsChanged OnSourceControlConflictsChanged;
};

namespace LoreSourceControlConflictResolutionDummyController
{

TSharedPtr<ILoreSourceControlConflictResolutionController> Get()
{
	static TSharedPtr<ILoreSourceControlConflictResolutionController> Controller = MakeShared<FLoreSourceControlConflictResolutionDummyController>();
	return Controller;
}

}
