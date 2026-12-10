// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:epic_common/preferences.dart';
import 'package:streaming_shared_preferences/streaming_shared_preferences.dart';

/// Which type of actor properties to display in the details panel.
enum DetailsPropertyDisplayType {
  appearance,
  orientation,
}

/// Holds user settings used in the Details tab.
class DetailsTabSettings {
  DetailsTabSettings(PreferencesBundle preferences)
      : detailsPropertyDisplayType = preferences.persistent.getEnum(
          'colorGradingTab.detailsPropertyDisplayType',
          defaultValue: DetailsPropertyDisplayType.appearance,
          enumValues: DetailsPropertyDisplayType.values,
        );

  /// Which type of actor properties to display in the details panel.
  final Preference<DetailsPropertyDisplayType> detailsPropertyDisplayType;
}
