// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeActions.h"

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasDisplaySource.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasRunLauncher.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasNodeActions"

namespace
{
	/**
	 * What this node is showing, and where it actually lives.
	 *
	 * Through the container walk, deliberately: the web's toolbar resolves its result through
	 * `getDisplayNode`, so Download on a subgraph downloads the picture the subgraph is drawing and
	 * not nothing at all. Run does NOT use this -- pressing Run on a container has to mean the
	 * container -- which is why the walk is a helper here rather than folded into the context.
	 */
	struct FDisplayResult
	{
		FUnrealCanvasNodeResult Result;
		FString CanvasId;
		FString NodeId;
		bool bResolved = false;
	};

	FDisplayResult ResolveDisplay(const FUnrealCanvasNodeActionContext& Context)
	{
		FDisplayResult Out;
		if (!Context.IsValid())
		{
			return Out;
		}

		const UnrealCanvasDisplaySource::FTarget Target =
			UnrealCanvasDisplaySource::ResolveTarget(Context.NodeJson, Context.CanvasId, Context.NodeId);
		if (!Target.NodeJson.IsValid())
		{
			return Out;
		}

		Out.CanvasId = Target.CanvasId;
		Out.NodeId = Target.NodeId;
		Out.Result = FUnrealCanvasNodeResult::Resolve(Target.NodeJson, Target.CanvasId, FUnrealCanvasResultCache::Get());

		// The pass the user picked, same key the body and the maximized view read. Without it a
		// multi-pass Unreal Render downloads Beauty forever regardless of the tab on screen.
		const FUnrealCanvasViewKey ViewKey{ Out.CanvasId, Out.NodeId };
		Out.Result.SelectPass(FUnrealCanvasViewStateStore::Get().GetActivePass(ViewKey, Target.NodeJson));

		Out.bResolved = true;
		return Out;
	}

	/** The file the strip would act on, or empty. */
	FString DisplayFile(const FUnrealCanvasNodeActionContext& Context)
	{
		const FDisplayResult Display = ResolveDisplay(Context);
		return Display.bResolved ? Display.Result.PrimaryFile : FString();
	}

	FName KindOf(const FUnrealCanvasNodeActionContext& Context)
	{
		FString Kind;
		return Context.NodeJson.IsValid() && Context.NodeJson->TryGetStringField(TEXT("kind"), Kind)
			? FName(*Kind) : NAME_None;
	}

	/** True while THIS node has an execution of its own in flight. Deliberately not the "effectively
	 *  running" answer a container's throbber uses -- that one counts inner runs, and a Download
	 *  greyed because something two levels down is busy would look broken. */
	bool IsRunning(const FUnrealCanvasNodeActionContext& Context)
	{
		return FUnrealCanvasRunLauncher::IsRunning(Context.CanvasId, Context.NodeId);
	}

	/** A human-facing name for a downloaded or promoted artifact: the node's name when it has one,
	 *  its id otherwise. Not the file's own name -- results are called things like `output.glb`, and
	 *  a Content Browser full of `output` is a Content Browser nobody can read. */
	FString NodeLabel(const FUnrealCanvasNodeActionContext& Context)
	{
		FString Name;
		if (Context.NodeJson.IsValid() && Context.NodeJson->TryGetStringField(TEXT("name"), Name) && !Name.IsEmpty())
		{
			return Name;
		}
		return Context.NodeId;
	}

	const TArray<FUnrealCanvasNodeAction>& BuildRegistry()
	{
		static const TArray<FUnrealCanvasNodeAction> Registry = []()
		{
			TArray<FUnrealCanvasNodeAction> Actions;

			// ── Run ──────────────────────────────────────────────────────────────
			Actions.Add({
				TEXT("run"),
				LOCTEXT("RunLabel", "Run"),
				[](const FUnrealCanvasNodeActionContext&) { return LOCTEXT("RunTip", "Run this node (Ctrl+Enter)"); },
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					return FUnrealCanvasRunLauncher::IsRunnableNode(Context.NodeJson, KindOf(Context))
						&& !IsRunning(Context);
				},
				nullptr,
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					// RunChain, not Run: pressing Run on a generator whose upstream has never produced
					// anything cannot build a request, and refusing is not what the user asked for. For
					// a node whose inputs are already there this is the same single dispatch.
					FUnrealCanvasRunLauncher::RunChain(
						Context.Doc.ToSharedRef(), Context.CanvasId, { Context.NodeId }, Context.CanvasPath);
				},
				EUnrealCanvasNodeActionTone::Positive,
				/*bPrimary*/ true,
			});

			// ── Stop ─────────────────────────────────────────────────────────────
			Actions.Add({
				TEXT("stop"),
				LOCTEXT("StopLabel", "Stop"),
				[](const FUnrealCanvasNodeActionContext&) { return LOCTEXT("StopTip", "Stop this node's run (Ctrl+Shift+Enter)"); },
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					return FUnrealCanvasRunLauncher::IsRunnableNode(Context.NodeJson, KindOf(Context))
						&& IsRunning(Context);
				},
				nullptr,
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					FUnrealCanvasRunLauncher::Cancel(Context.CanvasId, Context.NodeId);
				},
				EUnrealCanvasNodeActionTone::Destructive,
				// Primary for the same reason Run is: a run in flight is the one thing a user may urgently
				// want to act on, and a Stop that appears only on hover is a Stop you have to hunt for.
				/*bPrimary*/ true,
			});

			// ── Download ─────────────────────────────────────────────────────────
			Actions.Add({
				TEXT("download"),
				LOCTEXT("DownloadLabel", "Save"),
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					return FText::Format(LOCTEXT("DownloadTipFmt", "Save {0} to disk"),
						FText::FromString(FPaths::GetCleanFilename(DisplayFile(Context))));
				},
				[](const FUnrealCanvasNodeActionContext& Context) { return !DisplayFile(Context).IsEmpty(); },
				[](const FUnrealCanvasNodeActionContext& Context) { return !IsRunning(Context); },
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					const FString Source = DisplayFile(Context);
					IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
					if (Source.IsEmpty() || !Desktop)
					{
						return;
					}

					// Named for the node with the result's own extension kept: the extension is what makes
					// the file openable, and the name is what makes it findable a week later.
					const FString Suggested = FString::Printf(TEXT("%s.%s"),
						*FPaths::MakeValidFileName(NodeLabel(Context)), *FPaths::GetExtension(Source));

					const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
					TArray<FString> Chosen;
					const FString Filter = FString::Printf(TEXT("%s file|*.%s|All files|*.*"),
						*FPaths::GetExtension(Source).ToUpper(), *FPaths::GetExtension(Source));
					if (!Desktop->SaveFileDialog(Parent, LOCTEXT("SaveTitle", "Save result").ToString(),
						FPaths::ProjectSavedDir(), Suggested, Filter, EFileDialogFlags::None, Chosen)
						|| Chosen.Num() == 0)
					{
						return;
					}

					// Copy, never move: the source is the result cache's own copy of the artifact, and
					// moving it out would empty the node that is drawing it.
					const bool bCopied = IFileManager::Get().Copy(*Chosen[0], *Source, /*bReplace*/ true) == COPY_OK;
					UE_LOGF(LogUnrealCanvasGraphEditor, Log, "Unreal Canvas save: %ls -> %ls (%ls)",
						*Source, *Chosen[0], bCopied ? TEXT("ok") : TEXT("FAILED"));
				},
			});

			// ── Import to Content Browser ────────────────────────────────────────
			// The web calls this "CB", and it is the same operation: take the artifact the node is
			// showing and put a real UAsset in the project. Gated on the *conversion cache* knowing
			// the extension rather than on the node kind or on a mesh/splat list -- a format the cache
			// learns to import gets this button with no edit here.
			Actions.Add({
				TEXT("contentBrowser"),
				LOCTEXT("CbLabel", "CB"),
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					return LOCTEXT("CbTip", "Import to Content Browser");
				},
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					const FDisplayResult Display = ResolveDisplay(Context);
					if (!Display.bResolved || Display.Result.PrimaryFile.IsEmpty())
					{
						return false;
					}
					// Both halves, because either alone lies: an extension the cache cannot convert has
					// nothing to promote, and an artifact with no content hash has no cache key, so the
					// button would open a dialog and then fail.
					return UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(
							FPaths::GetExtension(Display.Result.PrimaryFile)) != nullptr
						&& UUnrealCanvasAssetConversionCache::IsValidArtifactHash(Display.Result.ContentHash);
				},
				[](const FUnrealCanvasNodeActionContext& Context) { return !IsRunning(Context); },
				[](const FUnrealCanvasNodeActionContext& Context)
				{
					const FDisplayResult Display = ResolveDisplay(Context);
					UUnrealCanvasAssetConversionCache* Cache = GEditor
						? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
					const FUnrealCanvasConversionKindDesc* Desc = Display.bResolved
						? UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(
							FPaths::GetExtension(Display.Result.PrimaryFile))
						: nullptr;
					if (!Cache || !Desc)
					{
						return;
					}

					const FString DestName = FPaths::MakeValidFileName(NodeLabel(Context));
					TArray<UObject*> Promoted;
					const bool bPromoted = Cache->PromoteEntry(
						Desc->Kind, Display.Result.PrimaryFile, Display.Result.ContentHash,
						UE::UnrealCanvas::ExternalNames::GeneratedContentRoot, DestName, /*RequiredPrimaryClass*/ FString(),
						/*bCenterAtGround*/ false, /*bReplaceExisting*/ true, Promoted);

					if (!bPromoted)
					{
						// The one case worth handling rather than reporting: nothing has converted this
						// artifact yet, so there is no cache entry to promote. Ask for one urgently and
						// let the user press the button again -- rather than silently doing nothing, and
						// rather than holding the game thread on an import.
						FString AssetPath;
						const FString Status = Cache->EnqueueConvert(
							Desc->Kind, Display.Result.PrimaryFile, Display.Result.ContentHash,
							/*bUrgent*/ true, AssetPath);
						UE_LOGF(LogUnrealCanvasGraphEditor, Log,
							"Unreal Canvas CB import: nothing cached for %ls, conversion %ls",
							*Context.NodeId, *Status);
						return;
					}

					UE_LOGF(LogUnrealCanvasGraphEditor, Log, "Unreal Canvas CB import: %d asset(s) into %ls/%ls",
						Promoted.Num(), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot, *DestName);

					if (Promoted.Num() > 0)
					{
						FContentBrowserModule& Browser =
							FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
						Browser.Get().SyncBrowserToAssets(Promoted);
					}
				},
			});

			// ── Maximize ─────────────────────────────────────────────────────────
			Actions.Add({
				TEXT("maximize"),
				LOCTEXT("MaximizeLabel", "Max"),
				[](const FUnrealCanvasNodeActionContext&) { return LOCTEXT("MaximizeTip", "Maximize this node (Space)"); },
				[](const FUnrealCanvasNodeActionContext& Context) { return Context.Maximize.IsBound(); },
				nullptr,
				[](const FUnrealCanvasNodeActionContext& Context) { Context.Maximize.ExecuteIfBound(); },
			});

			// No Delete. It was here to match the web's strip, and on a node title bar it is the one
			// button whose accident is unrecoverable in a glance -- it sits a few pixels from Maximize,
			// which is the button a user reaches for constantly, and a node destroyed by a mis-hit takes
			// its versions out of view with it. Del and the node's right-click menu both still delete,
			// and both require an intent the strip does not: a keypress aimed at a selection, or two
			// clicks through a menu. Nothing else was removed to make room, so this is a deliberate
			// asymmetry with the web rather than a port gap (user, 2026-08-27).

			return Actions;
		}();

		return Registry;
	}

	FLinearColor ColorOf(EUnrealCanvasNodeActionTone Tone)
	{
		switch (Tone)
		{
		case EUnrealCanvasNodeActionTone::Positive:    return FLinearColor(0.42f, 0.78f, 0.45f);
		case EUnrealCanvasNodeActionTone::Destructive: return FLinearColor(0.97f, 0.44f, 0.44f);
		default:                                 return FLinearColor(0.85f, 0.85f, 0.85f);
		}
	}
}

namespace UnrealCanvasNodeActions
{
	const TArray<FUnrealCanvasNodeAction>& All()
	{
		return BuildRegistry();
	}

	TArray<const FUnrealCanvasNodeAction*> EligibleFor(const FUnrealCanvasNodeActionContext& Context)
	{
		TArray<const FUnrealCanvasNodeAction*> Out;
		if (!Context.IsValid())
		{
			return Out;
		}
		for (const FUnrealCanvasNodeAction& Action : All())
		{
			if (Action.IsEligible && Action.IsEligible(Context))
			{
				Out.Add(&Action);
			}
		}
		return Out;
	}

	TSharedRef<SWidget> BuildStrip(
		TFunction<FUnrealCanvasNodeActionContext()> Provider, const FString& SurfaceTag, TAttribute<bool> ShowSecondary)
	{
		const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);

		for (const FUnrealCanvasNodeAction& Action : All())
		{
			// By value into every lambda below. The registry is a function-local static that outlives
			// every widget, so a reference would be safe -- but a copied POD-ish descriptor makes that
			// independent of where the registry ends up living, and the strip is built once per host.
			const FUnrealCanvasNodeAction Copy = Action;
			const TFunction<FUnrealCanvasNodeActionContext()> Get = Provider;
			const FString Tag = FString::Printf(TEXT("UnrealCanvas.NodeAction.%s.%s"), *SurfaceTag, *Copy.Id.ToString());

			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(1.f, 0.f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ContentPadding(FMargin(5.f, 1.f))
					.AddMetaData<FTagMetaData>(FTagMetaData(*Tag))
					.Visibility_Lambda([Copy, Get, ShowSecondary]()
					{
						// Room first, because it is the cheaper question and the answer does not depend on
						// the node at all.
						if (!Copy.bPrimary && !ShowSecondary.Get(true))
						{
							return EVisibility::Collapsed;
						}
						const FUnrealCanvasNodeActionContext Context = Get();
						return Context.IsValid() && Copy.IsEligible && Copy.IsEligible(Context)
							? EVisibility::Visible : EVisibility::Collapsed;
					})
					.IsEnabled_Lambda([Copy, Get]()
					{
						if (!Copy.IsEnabled)
						{
							return true;
						}
						const FUnrealCanvasNodeActionContext Context = Get();
						return Context.IsValid() && Copy.IsEnabled(Context);
					})
					.ToolTipText_Lambda([Copy, Get]()
					{
						const FUnrealCanvasNodeActionContext Context = Get();
						return Copy.ToolTip && Context.IsValid() ? Copy.ToolTip(Context) : Copy.Label;
					})
					.OnClicked_Lambda([Copy, Get]()
					{
						const FUnrealCanvasNodeActionContext Context = Get();
						// Re-checked at the click, not just at the draw: a run can start between the
						// frame that drew the button and the frame the press lands on, and Slate does
						// not re-ask before delivering the click.
						if (Context.IsValid() && Copy.Execute
							&& (!Copy.IsEligible || Copy.IsEligible(Context))
							&& (!Copy.IsEnabled || Copy.IsEnabled(Context)))
						{
							Copy.Execute(Context);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(Copy.Label)
						.TextStyle(FAppStyle::Get(), "SmallText")
						.ColorAndOpacity(FSlateColor(ColorOf(Copy.Tone)))
					]
				];
		}

		return Row;
	}
}

#undef LOCTEXT_NAMESPACE
