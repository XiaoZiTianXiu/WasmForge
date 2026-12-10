// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

package com.epicgames.live_link_vcam.util

/** A thin wrapper for an object that allows it to be registered and looked up by its ID. */
open class WrappedIdObject<T>(val inner: T) : IdObject() {
    override fun dispose() {}
}
