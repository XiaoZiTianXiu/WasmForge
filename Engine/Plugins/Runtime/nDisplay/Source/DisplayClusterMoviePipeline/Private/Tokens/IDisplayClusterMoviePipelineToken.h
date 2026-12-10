// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IDisplayClusterViewport;
class FDisplayClusterViewport_Context;

namespace UE::DisplayClusterMoviePipeline
{
	struct FViewportCameraInfo;

	/**
	 * One nDisplay token: a File Name Format token and the file metadata written for it.
	 *
	 * The metadata key of the token value is "<prefix>/<key path>/<key name>", e.g. "<prefix>/ndisplay/node/name".
	 * All tokens are registered in FTokenRegistry.
	 */
	class IToken
	{
	public:
		virtual ~IToken() = default;

		/**
		 * Unique token name, e.g. "ndisplay_node". Never empty: FTokenRegistry::FindToken() looks tokens up by it.
		 * For filename tokens (see IsFilenameToken()) it is also the File Name Format token without braces, so it uses
		 * lowercase letters, digits and '_' only.
		 * Metadata-only tokens use their key path with '/' replaced by '_', e.g. "ndisplay_viewport_view_data" for "ndisplay/viewport/view_data".
		 */
		virtual const TCHAR* GetTokenName() const = 0;

		/**
		 * Returns true if this token is a File Name Format token: {<token name>} is resolved in output file names
		 * and offered by the editor UI. False for metadata-only tokens.
		 */
		virtual bool IsFilenameToken() const
		{
			return true;
		}

		/**
		 * Metadata group this token's key lives in, e.g. "ndisplay/node".
		 * Leaf tokens return the group of their parent token (e.g. "ndisplay/node" for the node host).
		 * nullptr if the token writes no metadata. Empty puts the key name directly under the metadata prefix.
		 */
		virtual const TCHAR* GetMetadataKeyPath() const
		{
			return nullptr;
		}

		/**
		 * Key name under the key path: returns "name" for "ndisplay/node", giving "ndisplay/node/name".
		 * nullptr if the token writes no metadata. Empty uses the key path itself as the key, e.g. "ndisplay/dcra".
		 */
		virtual const TCHAR* GetMetadataKeyName() const
		{
			return nullptr;
		}

		/**
		 * Returns true if this token applies to the given camera.
		 *
		 * A token can have a value that does not describe the camera. For example, inner frustum and chromakey
		 * viewports are rendered once for the whole cluster, so the node tokens do not apply to them,
		 * even though their cluster node info is set.
		 *
		 * @param InCameraInfo  Camera to check.
		 */
		virtual bool IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const
		{
			return true;
		}

		/**
		 * Token value for the given camera. Used as the filename argument, the metadata value and a part of the unique camera name.
		 * Default: empty, for metadata-only tokens.
		 */
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
		{
			return TEXT("");
		}

		/**
		 * Adds the file metadata of this token for the given camera.
		 * Default: "<prefix>/<key path>/<key name>" = GetTokenValue(), when the key path and the key name are not nullptr
		 * and the value is not empty. Empty key path or key name segments are skipped.
		 * Overrides that add more keys call this first.
		 *
		 * @param InCameraInfo      Camera whose values are written.
		 * @param InMetadataPrefix  Metadata prefix of the render pass (see UE::MoviePipeline::GetMetadataPrefixPath()).
		 * @param InViewport        nDisplay viewport of the camera.
		 * @param InOutMetadata     Map receiving the metadata key/value pairs.
		 */
		virtual void GetFileMetadata(
			const FViewportCameraInfo& InCameraInfo,
			const FString& InMetadataPrefix,
			const IDisplayClusterViewport& InViewport,
			TMap<FString, FString>& InOutMetadata) const;

	protected:
		/**
		 * Returns "<InMetadataPrefix>/<InKeyPath>/<InKeyName>", e.g. "<prefix>/ndisplay/node/name".
		 * Empty and nullptr segments are skipped, e.g. "<prefix>/ndisplay/dcra" for an empty key name.
		 */
		static FString MakeMetadataKey(const FString& InMetadataPrefix, const TCHAR* InKeyPath, const TCHAR* InKeyName = nullptr);

		/** Render context of the camera in the viewport, nullptr if InCameraInfo.ContextNum is not valid for the viewport. */
		static const FDisplayClusterViewport_Context* FindContext(const FViewportCameraInfo& InCameraInfo, const IDisplayClusterViewport& InViewport);
	};
} //~ namespace UE::DisplayClusterMoviePipeline
