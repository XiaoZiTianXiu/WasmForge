// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Graph/MovieGraphConfig.h"

/**
 * Gives the runtime graph access to its editor representation (UMoviePipelineEdGraph), which lives in an editor module the runtime module
 * can't depend on. Implemented by the MovieRenderPipelineEditor module, which is the only module allowed to register it (see
 * UMovieGraphConfig::SetEditorBridge()).
 */
class IMovieGraphEditorBridge
{
public:
	virtual ~IMovieGraphEditorBridge() = default;

	/** Gets every comment box in the graph's editor representation. */
	virtual TArray<FMovieGraphCommentBox> GetCommentBoxes(const UMovieGraphConfig* InGraph) const = 0;

	/** Adds a comment box, creating the graph's editor representation first if needed. Returns the new comment box with its ID assigned. */
	virtual FMovieGraphCommentBox AddCommentBox(UMovieGraphConfig* InGraph, const FMovieGraphCommentBox& InCommentBox) = 0;

	/**
	 * Changes an existing comment box's text, position, size, color and font size to the values in InCommentBox. InCommentBox's ID selects
	 * which comment box to change. Returns false, and changes nothing, if the graph has no comment box with that ID.
	 */
	virtual bool UpdateCommentBox(UMovieGraphConfig* InGraph, const FMovieGraphCommentBox& InCommentBox) = 0;

	/** Removes the comment box with the given ID. Returns false if the graph has no such comment box. */
	virtual bool RemoveCommentBox(UMovieGraphConfig* InGraph, const FGuid& InCommentBoxId) = 0;

	/** Determines whether the user is allowed to modify the graph's asset, based on the editor's writable folder permissions. */
	virtual bool IsGraphWritable(const UMovieGraphConfig* InGraph) const = 0;
};

namespace UE::MovieGraph::Private
{
	/**
	 * Determines if a script may modify InGraph, raising a script error on behalf of InFunctionName if it can't. True for a null graph, or if
	 * the editor bridge isn't registered, since folder permissions only exist in the editor.
	 */
	bool CheckGraphIsWritableForScript(const UMovieGraphConfig* InGraph, const ANSICHAR* InFunctionName);
}

#endif // WITH_EDITOR
