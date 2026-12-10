// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';


type Props = {
  onChangeIcon: () => void;
  onRenameTabModal: () => void;
  onDuplicateTab: () => void;
}

export class Tab extends React.Component<Props> {
  render() {
    return (
      <div className="tabs-tab">
        <div className="button-list">
          <button tabIndex={-1} className="btn btn-secondary" onClick={this.props.onChangeIcon}>Change tab icon</button>
          <button tabIndex={-1} className="btn btn-secondary" onClick={this.props.onRenameTabModal}>Rename Tab</button>
          <button tabIndex={-1} className="btn btn-secondary" onClick={this.props.onDuplicateTab}>Duplicate Tab</button>
        </div>
      </div>
    );
  }
};
