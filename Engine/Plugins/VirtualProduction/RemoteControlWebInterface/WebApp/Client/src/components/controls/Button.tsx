// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';

type Props = {
  label?: React.ReactNode;
  onExecute?: () => void;
};

export class Button extends React.Component<Props> {

  onClick = () => {
    this.props.onExecute?.();
  }

  render() {
    return (
      <div className="widget-button-wrapper">
        <button className="widget-button" onClick={this.onClick}>
          {this.props.label || 'Button'}
        </button>
      </div>
    );
  }
}
