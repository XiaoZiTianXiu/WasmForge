// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Templates/UniquePtr.h"
#include "UnrealCanvasDragImports.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "UnrealCanvasDropPaths.generated.h"

class FDragDropOperation;
class FUnrealCanvasDragOutRelease;
class STextBlock;
class SUnrealCanvasDropPathTap;
class SWebBrowser;
class SWindow;

/**
 * Drags between the Unreal Canvas panel and the rest of the editor.
 *
 * Into the page: the OS paths of files dropped on the panel. A drop reaches the page as File objects, which carry a
 * name and bytes but no path, so the page had to copy a dropped file into its uploads folder before anything could use
 * it. For a large video that copy is the wait before first playback. With the path, the page can point the node at the
 * file where it is, the punch plays it at once, and the import copies it into the project in the background.
 *
 * Out of the page: a drag the page started, handed to Unreal as a drag of the files it prepared (BeginDragOut).
 *
 * From another editor: in Unreal Canvas App, the page hears of assets let go over the App from the editor it is
 * connected to (WatchAssetDrags), which knows the App by its ProcessId and says where in desktop pixels (PanelPointAt).
 *
 * Bound on the browser as `drop`: window.ue.drop.takedroppedfiles(), window.ue.drop.begindragout(request),
 * window.ue.drop.setdragoutlabel(label), window.ue.drop.processid(), window.ue.drop.panelpointat(x, y).
 */
UCLASS()
class UUnrealCanvasDropBinding : public UObject
{
	GENERATED_BODY()

public:
	virtual void BeginDestroy() override;

	/** JS-callable: the files of the drag that last entered the panel, as a
	 *  JSON array of absolute paths, then forgets them. "[]" when there are
	 *  none, or when they are older than a drop could be. */
	UFUNCTION()
	FString TakeDroppedFiles();

	/**
	 * JS-callable: carries on the user's drag in the page as a Slate drag of files, which the rest of the editor takes as
	 * it takes files dragged from the desktop. The Content Browser imports them into the folder they are dropped on. The
	 * level viewport has them imported into the request's folder and places what that made where they are dropped; an
	 * import it made for a drag that then ended elsewhere is deleted.
	 *
	 * Request is JSON: {"files": [absolute paths], "folder": "/Game/...", "label": "what the cursor shows"}.
	 * Refused unless the left mouse button is down: the page asks in the middle of the user's own drag.
	 *
	 * While the drag lasts the page hears `ue:drag-out-move` {x, y, outside} whenever the cursor moves: its desktop
	 * position, and whether it is off every window of this process (over another program, such as the editor Unreal
	 * Canvas App is connected to, which the page can hand the drop to). It hears `ue:drag-out-end` {x, y, outside} once
	 * the drag is over, whatever took it: where the mouse button went up, or the cursor if the drag ended another way.
	 *
	 * @return Whether the drag started.
	 */
	UFUNCTION()
	bool BeginDragOut(const FString& Request);

	/** JS-callable: what the cursor label of the drag in progress says, such as where a drop there would go. */
	UFUNCTION()
	void SetDragOutLabel(const FString& Label);

	/** JS-callable: this process's id, by which another editor tells a drag over this process's windows. */
	UFUNCTION()
	int32 ProcessId() const;

	/**
	 * JS-callable: where the desktop point (X, Y) is on the panel, as JSON {u, v, inside}: u and v the point as a
	 * fraction of the panel across and down, as `ue:asset-drop` gives a drop point, and inside whether the point is on
	 * the panel with no other window on top of it there.
	 */
	UFUNCTION()
	FString PanelPointAt(float X, float Y) const;

	void SetDraggedFiles(const TArray<FString>& InFiles);

	/** The panel showing this binding's page: a drag the page hands over starts from it. */
	void SetPanel(const TSharedRef<SUnrealCanvasDropPathTap>& InPanel);

private:
	bool TickDragOut(float DeltaTime);
	void EndDragOut();
	/** A desktop position, and whether it is off every window of this process, as JSON. */
	FString CursorDetail(const FVector2f& Point) const;

	TArray<FString> Files;
	double CapturedAt = 0.0;

	TWeakPtr<SUnrealCanvasDropPathTap> Panel;

	/** The drag BeginDragOut started, while it lasts. */
	TWeakPtr<FDragDropOperation> DragOut;
	TUniquePtr<FUnrealCanvasDragImports> DragOutImports;
	TSharedPtr<SWindow> DragOutDecorator;
	TSharedPtr<STextBlock> DragOutLabel;
	/** Where the cursor was when the page last heard it move. */
	FVector2f DragOutCursor = FVector2f::ZeroVector;
	/** Sees where the button goes up to drop, which the ticker finds only a tick later, after the cursor may have moved. */
	TSharedPtr<FUnrealCanvasDragOutRelease> DragOutRelease;
	FTSTicker::FDelegateHandle DragOutTicker;
};

/**
 * Wraps the browser and the native previews drawn over it. Sees the files of an OS drag as it enters: Slate sends
 * drag-enter to every widget the cursor moves into, so this sees the paths while the browser below it still handles
 * the drag and the drop.
 *
 * Takes asset drags (the Content Browser's) for the page. The browser takes only OS drags and leaves any other to
 * bubble up to here, and a 3D preview, which takes the pointer for its camera, takes no drag; their drop is sent to
 * the page as the `ue:asset-drop` event.
 */
class SUnrealCanvasDropPathTap : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasDropPathTap) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UUnrealCanvasDropBinding>, Binding)
		/** The page events go to. */
		SLATE_ARGUMENT(TSharedPtr<SWebBrowser>, Browser)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

	/** Dispatches the window CustomEvent EventName with Detail (a JSON value) on the page, when there is one. */
	void DispatchPageEvent(const TCHAR* EventName, const FString& Detail) const;

private:
	TWeakObjectPtr<UUnrealCanvasDropBinding> Binding;
	TWeakPtr<SWebBrowser> Browser;
};
