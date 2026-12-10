// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Which child canvas does this node point at?
 *
 * Unreal Canvas canvases nest: a subgraph, subcanvas or workflow node is a container whose contents are
 * ANOTHER canvas document, addressed by id. The pointer is a document fact, not a kind fact, so
 * nothing here asks what kind a node is -- a node that carries the pointer has a child canvas, and
 * that is the whole test. It mirrors `getChildCanvasId` in the web UI's `lib/nodes/childCanvases.ts`,
 * which exists for the same reason this does: five separate walkers had each re-implemented the rule
 * slightly differently, and they disagreed.
 *
 * LIVENESS, not enumeration. This answers "where does double-clicking this node take me", which is
 * the live pointer only. A container also references every canvas it has ever snapshotted
 * (`versions[].canvasId`, legacy `params.subgraphVersions[]`); those are history, and a navigation
 * surface that offered them would be offering to open retired copies. The web draws the same line --
 * its life-cycle walkers (save, package, deep-copy) enumerate history, its UI dives do not.
 */
namespace UnrealCanvasChildCanvas
{
	/**
	 * The child canvas id this node currently points at, or empty when it has no child.
	 *
	 * `params.subgraphId` is the live pointer -- the web keeps it in step with the active snapshot
	 * version whenever a version is minted or selected. The bare `subgraphId` field is where nodes
	 * saved before params became authoritative kept it.
	 *
	 * Deliberately NOT falling back to the active snapshot version's `canvasId`, even though a
	 * snapshot names a canvas and it would be one more line: measured over the 300-canvas reference
	 * corpus, all 264 container nodes carry `params.subgraphId`, none carry only the legacy field,
	 * none carry only a snapshot, and the live pointer disagrees with the active snapshot exactly
	 * zero times. A fallback with no case to serve is a rule that can only ever drift from the web's.
	 *
	 * A Subscript node's hidden `_scriptCanvasId` canvas is excluded on purpose, matching the web:
	 * it is derived machinery rather than a surface anyone authored, and 7 nodes in the corpus have
	 * one. If that canvas ever becomes something to show, it wants its own affordance, not this one.
	 */
	UNREALCANVASCLIENT_API FString ResolveLiveId(const TSharedPtr<FJsonObject>& NodeJson);
}
