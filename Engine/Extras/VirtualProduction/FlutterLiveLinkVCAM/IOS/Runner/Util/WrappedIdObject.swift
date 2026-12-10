// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import Foundation

/// A thin wrapper for an object that allows it to be registered and looked up by its ID.
class WrappedIdObject<T>: IdObject {
  let inner: T
  
  init(inner: T) {
    self.inner = inner
  }
}
