import Gio from 'gi://Gio';
import GObject from 'gi://GObject';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const SCHEMA = 'org.adishatz.Mps';
const KEY = 'suspend-power-saving';

const BooleanToggle = GObject.registerClass(
class BooleanToggle extends QuickSettings.QuickToggle {
    constructor(settings) {
        super({
            title: 'Suspend',
            iconName: 'battery-low-symbolic',
            toggleMode: true,
        });

        settings.bind(KEY, this, 'checked', Gio.SettingsBindFlags.DEFAULT);
    }
});

export default class SecondsToggleExtension extends Extension {
    enable() {
        this._settings = new Gio.Settings({schema_id: SCHEMA});
        this._indicator = new QuickSettings.SystemIndicator();
        this._indicator.quickSettingsItems.push(new BooleanToggle(this._settings));
        Main.panel.statusArea.quickSettings.addExternalIndicator(this._indicator);
    }

    disable() {
        this._indicator.quickSettingsItems.forEach(item => item.destroy());
        this._indicator.destroy();
        this._indicator = null;
        this._settings = null;
    }
}
