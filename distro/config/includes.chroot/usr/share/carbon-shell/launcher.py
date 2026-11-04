#!/usr/bin/python3
import subprocess

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import Gtk


BROWSER_START = "file:///usr/share/carbon-shell/browser-start.html"
TILES = [
    {
        "title": "Files",
        "detail": "Browse local files and disks",
        "icon": "folder",
        "style": "files",
        "command": ["thunar"],
    },
    {
        "title": "Browser",
        "detail": "Browse the web",
        "icon": "web-browser",
        "style": "browser",
        "command": ["firefox-esr", "--new-window", BROWSER_START],
    },
    {
        "title": "Software",
        "detail": "Find and update applications",
        "icon": "system-software-install",
        "style": "software",
        "command": ["gnome-software"],
    },
    {
        "title": "Settings",
        "detail": "Configure desktop and devices",
        "icon": "preferences-system",
        "style": "settings",
        "command": ["xfce4-settings-manager"],
    },
    {
        "title": "Google",
        "detail": "Gmail, Drive, Docs and Calendar",
        "icon": "applications-internet",
        "style": "google",
        "command": ["firefox-esr", "--new-window", "https://mail.google.com/"],
    },
    {
        "title": "Microsoft 365",
        "detail": "Outlook, Office and Teams",
        "icon": "applications-office",
        "style": "microsoft",
        "command": ["firefox-esr", "--new-window", "https://www.microsoft365.com/"],
    },
    {
        "title": "Install",
        "detail": "Install CARBON to a disk",
        "icon": "drive-harddisk",
        "style": "install",
        "command": ["pkexec", "calamares"],
    },
]

CSS = b"""
window { background-color: #101820; color: #f1f5f7; }
headerbar { background: #18232c; color: #f1f5f7; border: 0; }
headerbar label { font-weight: bold; }
label { color: #f1f5f7; }
.tile {
  border: 2px solid transparent;
  border-radius: 3px;
  color: #ffffff;
  min-height: 154px;
  padding: 18px;
  background-image: none;
}
.tile:hover, .tile:focus { border-color: #ffffff; }
.tile.files { background-color: #008da8; }
.tile.browser { background-color: #0878c9; }
.tile.software { background-color: #178c54; }
.tile.settings { background-color: #cc682b; }
.tile.google { background-color: #4d629e; }
.tile.microsoft { background-color: #b94b60; }
.tile.install { background-color: #536b74; }
.tile-title { font-size: 19px; font-weight: bold; }
.tile-detail { color: #e1eaee; font-size: 12px; }
.system-note { color: #9fb0b9; font-size: 12px; }
.action-button { background: #263640; color: #f1f5f7; border: 0; }
"""


class CarbonLauncher(Gtk.Window):
    def __init__(self):
        super().__init__(title="CARBON OS")
        self.set_default_size(1120, 780)
        self.set_position(Gtk.WindowPosition.CENTER)
        self.connect("destroy", Gtk.main_quit)

        provider = Gtk.CssProvider()
        provider.load_from_data(CSS)
        Gtk.StyleContext.add_provider_for_screen(
            self.get_screen(), provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.add(root)

        header = Gtk.HeaderBar()
        header.set_show_close_button(True)
        header.props.title = "CARBON OS"
        header.props.subtitle = "Your desktop"
        self.set_titlebar(header)

        content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=18)
        content.set_border_width(28)
        root.pack_start(content, True, True, 0)

        title = Gtk.Label()
        title.set_markup('<span size="xx-large" weight="bold">Start</span>')
        title.set_xalign(0)
        content.pack_start(title, False, False, 0)

        grid = Gtk.Grid()
        grid.set_column_spacing(14)
        grid.set_row_spacing(14)
        grid.set_column_homogeneous(True)
        grid.set_row_homogeneous(True)
        content.pack_start(grid, True, True, 0)

        for index, tile in enumerate(TILES):
            button = Gtk.Button()
            button.get_style_context().add_class("tile")
            button.get_style_context().add_class(tile["style"])
            button.connect("clicked", self.launch, tile["command"])

            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
            box.set_halign(Gtk.Align.START)
            icon = Gtk.Image.new_from_icon_name(tile["icon"], Gtk.IconSize.DIALOG)
            icon.set_pixel_size(36)
            box.pack_start(icon, False, False, 0)

            name = Gtk.Label(label=tile["title"])
            name.set_xalign(0)
            name.get_style_context().add_class("tile-title")
            box.pack_start(name, False, False, 0)

            detail = Gtk.Label(label=tile["detail"])
            detail.set_xalign(0)
            detail.get_style_context().add_class("tile-detail")
            box.pack_start(detail, False, False, 0)

            button.add(box)
            grid.attach(button, index % 3, index // 3, 1, 1)

        footer = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        terminal = Gtk.Button(label="Terminal")
        terminal.get_style_context().add_class("action-button")
        terminal.connect("clicked", self.launch, ["xfce4-terminal"])
        about = Gtk.Button(label="About CARBON")
        about.get_style_context().add_class("action-button")
        about.connect("clicked", self.show_about)
        footer.pack_start(terminal, False, False, 0)
        footer.pack_start(about, False, False, 0)

        note = Gtk.Label(label="Debian Linux  |  Local account session  |  Applications open in their own windows")
        note.set_xalign(0)
        note.get_style_context().add_class("system-note")
        footer.pack_end(note, False, False, 0)
        content.pack_end(footer, False, False, 0)

    def launch(self, _button, command):
        try:
            subprocess.Popen(command, start_new_session=True)
        except OSError as error:
            dialog = Gtk.MessageDialog(
                transient_for=self,
                flags=Gtk.DialogFlags.MODAL,
                message_type=Gtk.MessageType.ERROR,
                buttons=Gtk.ButtonsType.CLOSE,
                text="Could not start application",
            )
            dialog.format_secondary_text(str(error))
            dialog.run()
            dialog.destroy()

    def show_about(self, _button):
        dialog = Gtk.MessageDialog(
            transient_for=self,
            flags=Gtk.DialogFlags.MODAL,
            message_type=Gtk.MessageType.INFO,
            buttons=Gtk.ButtonsType.CLOSE,
            text="CARBON OS",
        )
        dialog.format_secondary_text(
            "A Debian-based desktop preview with a tile launcher, local Linux accounts, "
            "APT and GNOME Software, Firefox, and XFCE system services."
        )
        dialog.run()
        dialog.destroy()


if __name__ == "__main__":
    window = CarbonLauncher()
    window.show_all()
    Gtk.main()
