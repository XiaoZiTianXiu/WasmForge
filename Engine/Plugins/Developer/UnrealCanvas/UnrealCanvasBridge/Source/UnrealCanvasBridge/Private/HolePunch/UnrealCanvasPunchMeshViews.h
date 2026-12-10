// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Map views the punch draws for mesh content: the web View picker's choice
// (meshViews.ts in the web frontend repo), carried as the rect's "mode". Each one is the
// editor's own rendering (a buffer visualization, the mesh-edges overlay, or
// the modeling tools' UV checker material), so the view shows what Unreal
// renders rather than a web approximation.

#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

struct FUnrealCanvasPunchMeshView
{
	/** The web's id, e.g. "baseColor". */
	const TCHAR* Id = nullptr;
	/** Buffer visualization drawn instead of the lit scene, or NAME_None. */
	FName BufferVisualization;
	/** Triangle edges over the lit surface. */
	bool bMeshEdges = false;
	/** Every material slot drawn with the UV checker. */
	bool bUVChecker = false;
	/** The Unlit view mode: base color and emissive, no light. */
	bool bUnlit = false;
};

namespace UnrealCanvasPunchMeshViews
{
	/** The view for a web id. Null for "lit", "" and ids this build does not draw. */
	const FUnrealCanvasPunchMeshView* Find(const FString& Id);

	/** The ids this build draws, "lit" first: the web punches only these and
	 *  draws any other view itself. */
	TArray<FString> Supported();

	/** A new UV checker material instance (transient; the caller keeps it alive). */
	UMaterialInterface* NewUVCheckerMaterial();
}
