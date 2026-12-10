// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import Tentacle

extension Tentacle.TentacleProductId {
  /// Convert from a native Tentacle product ID to the Flutter equivalent.
  func toFlutter() -> TentacleProductId {
    switch (self) {
    case TentacleProductIdSyncE: return .syncE
    case TentacleProductIdTrackE: return .trackE
    default: return .generic
    }
  }
}
