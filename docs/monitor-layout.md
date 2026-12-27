# Per-monitor layout

Deskflow normally treats each computer as one rectangle, the bounding box of its monitors, and switches only on the outside of that rectangle. A monitor edge that sits inside the box, because another monitor of the same computer sticks out further, can never switch: the operating system will not move the pointer into the empty part of the box.

`section: layout` opts into a shared virtual desktop. Each computer reports the rectangles of its monitors. The server places each computer's group with an origin. The pointer switches when it hits a monitor edge that is not continued by another monitor of the same computer and that overlaps a monitor of a different computer.

## Migration

- No `section: layout` means the neighbour links behave exactly as before.
- A layout section replaces pointer switching. The links remain in the file and in the grid UI, and are ignored for the pointer while the layout is present.
- Hot keys (`switchInDirection`) are unchanged. A `switchToScreen` hotkey that names an unknown computer, or a computer marked `disabled` in the general computer table, is skipped and logged. It does not stop the core. The hotkey target list in the GUI is that same computer table.
- A peer that speaks protocol 1.8 or older is one rectangle, the `DINF` shape, placed at that computer's origin.
- The server configuration dialog writes the section only when "Use monitor layout" is checked. The checkbox is off by default.
- An external config file is the only layout source while it is selected. The arrangement view reads that file's `section: layout` and does not also update the internal monitor layout. Add writes the section immediately, after saving a `.bak`. Dragging a computer, nudging it, editing its origin, or changing stack order only marks the dialog unsaved; Save writes the section (again keeping a `.bak`) and Cancel leaves the file as it was.
- Computers may overlap. Each placement has `z` in `section: layout` (and in the internal `monitorLayout` array). A higher `z` is in front. Old files omit `z`, which means 0; equal values keep file order with a later computer in front. Dropping a computer onto another raises it above what it covers. Where the rectangles overlap, the highest computer that is connected and not disabled receives the pointer. If that computer is missing, disconnected, or unreachable, the next one down receives it at the same point. When a higher computer connects again, it takes the pointer back immediately. There is no pinned layer: the hover fan and the four stack buttons only change this z-order. Computers further underneath stay paused, and this is separate from `computer_<name>/disabled`. Bring to front, move up one, move down one, and send to back reorder that overlap. The server can be reordered, and still cannot be disabled.
- With the internal config, the arrangement view writes `internalConfig/monitorLayout`. Adding a client registers `[computer_<name>]` in the general table and writes that one layout source.
- A computer with `computer_<name>/disabled=true` stays in the table and in the layout, so enabling it again restores the same position. Links to it are not connected, its monitor edges and pointer barriers are ignored, and hotkeys that target it are skipped.
- Clients that are connected or have reported geometry, and are not yet in the active layout, are listed on the Monitor layout tab. Add is what places them. The Computers tab stays disabled while an external file is in use.
- Computers named by the layout are added if they are not already known, so a layout-only file can be read. Link lines that name a disabled computer are skipped. Link lines that name a computer that is neither known nor disabled still fail the config, which is why Add registers the computer before the core is restarted.

## Protocol 1.9

The minor version becomes 9. Hello negotiates `min(client, server)`. Peers that settle below 9 never send or expect the new message.

After every `DINF`, a 1.9 client sends:

```
DMON <count:int16>
repeated count times: <name:string> <x:int32> <y:int32> <width:int32> <height:int32>
```

Coordinates are pixels in that computer's own space. The rectangle is half-open. `count` is at most 64. Non-positive sizes are ignored. `DINF` is still acknowledged with `CIAK`; `DMON` has no separate ack. The primary computer's monitors come from the local platform, not from this message.

The application version is intentionally not bumped here. That stays with the maintainers when the protocol change is accepted.

## What the server does

Connected computers that appear in the layout are placed at their configured origins. Live monitor rectangles replace the saved ones; the origin stays. A disconnected computer is not a switch target. Saved rectangles are the fallback when a connected computer has not reported any.

On a stack, the active layer is the front-most computer at the pointer that is connected and enabled. Disconnect, connect, monitor changes, and applying a new layout recompute that layer immediately. A dropped layer is left without a leave message, and the next available layer is entered at the same shared point. If none remain, the pointer jumps to the center of the primary computer, which is the same fallback as before. Cursor lock blocks promoting to a higher layer until the cursor is unlocked; it does not keep the pointer on a computer that has disconnected. The screen saver is left on its existing path. Switch delay and double-tap do not apply to this reconnect, because the layer changed rather than the pointer crossing an edge. Logs use the `stack <version>+<git>` tag and name the layer that changed, each layer that was skipped and why, and the layer that became active.

On the primary computer the pointer is still inside a monitor. The edge pixel (the jump zone, one pixel on current platforms) of a switchable edge is a hit. On a secondary computer the server integrates relative motion. A point that lands inside any monitor of that computer stays there, including when the segment crosses a gap between two of its own monitors. Leaving onto another computer carries the overshoot inward on the target, then clamps into that monitor.

Corner locking still uses the bounding box. Switch delay and double-tap still apply to edge crossings.

## Grouped and separate clients

Each client has a layout mode. The server computer stays one group: its monitors are not pulled apart, because a Wayland server can only barrier the outside of its own monitor union.

- `group` (the default). The client's monitors keep the relative positions reported by its operating system. The layout page drags them as one group, using that client's `origin`.
- `separate`. Each of that client's monitors has its own virtual top-left (`place`) and can be dragged on its own. Two client screens can sit on two different outer edges of the server. The pointer enters the screen that touches the edge it left, and the landing point is converted into that screen's real operating-system coordinates. Virtual neighbours are not the same as operating-system neighbours: after the screens are pulled apart, the server does not treat them as adjacent just because the client operating system still has them side by side. If you place them so their virtual edges touch again, the pointer does continue from one to the other, and the coordinates are still converted into the screen that was entered.

Switching is reversible. Turning separate mode off puts the screens back at `origin` plus their operating-system positions. The `place` lines stay in the config, so turning separate mode on again restores the positions that were dragged. Both the mode and the places are saved, and they are still there after a restart.

Old files have neither field. They stay in group mode.

```
mode = separate
place = laptop, -1920, 2160
place = VX2263, 6840, 459
```

`place` is the virtual top-left, in shared-desktop pixels. The `monitor` line is unchanged and is still that screen's rectangle on the client. A `place` whose name does not match a `monitor` is ignored. A separated monitor with no `place` falls back to `origin` plus its operating-system position. `mode = group`, or no `mode` line, ignores `place` for pointer switching but does not delete it.

## Wayland, X11, Windows, macOS

Wayland input capture only notices an edge that has a pointer barrier, and a barrier must lie on the outside of the union of the zones and on a single zone. The portal backend places barriers on the free parts of each zone edge (the parts no other zone touches, which includes concave notches) that overlap a switch edge. If the portal coordinates cannot be matched to those edges, it falls back to every free edge; a dead edge is captured and then released. Legacy mode, used when the layout is empty, still barriers only the outer bounding-box sides that have a neighbour.

Separating a client's screens does not move the server's own monitors. If two server screens touch in the operating system, their shared seam still cannot hold a barrier. Client screens are placed only in Deskflow's virtual layout, not by changing the client operating system's arrangement. On Windows that system arrangement cannot leave a gap between monitors anyway; corner-to-corner is as far as it goes.

X11, Windows, and macOS report pointer motion. The server treats the edge pixel as the switch. The Windows hook is told about a bounding-box side only when a switch edge lies on that extreme, so it does not trap the cursor on a dead outer edge. Interior edges are seen because the hook forwards every move and the compositor clamps the cursor to the monitor.

## Arrangement view

The tray menu and the View menu both have **Monitor layout**. That item opens a window that contains only this layout page, so the full Configure Server dialog is not required. The page is the same one as the Monitor layout tab, including grouped and separate clients, the lock icon, snap distance, and font size. Saving uses the same internal layout write, or the same external `section: layout` write, as Configure Server. Closing the window restarts a running server when the layout was saved.

The server configuration dialog opens maximized. Its title-bar button restores a normal window for that visit; the next open is maximized again. In group mode the Monitor layout tab drags each client as one group. A client with more than one screen shows a lock-and-chain icon on each of its screens. A closed lock means the screens are locked together in the arrangement the client reports. An open lock means the screens are unlocked and each one can be dragged, nudged, and given an exact top-left of its own. Clicking the icon switches that client; the click does not start a drag. The server has no icon and cannot be separated here. A client with a single screen has no icon unless it is already unlocked, so it can be locked again. The X and Y boxes edit the group origin while the screens are locked, and the selected screen's top-left while they are unlocked.

The Font box sets the point size of this page only, including the screen names and the controls. The default is 14. The choice is saved as `internalConfig/layoutFontSize`.

The Snap box sets the magnet distance. The unit is **screen pixels** of the layout window, not shared-desktop pixels. The default is 12, which is the distance the view used before the box existed. The view scales every screen to fit the window, so the desktop distance that snaps is `max(1, round(screenPixels / scale))` and grows when the layout is zoomed out. The on-screen distance stays the size you set. Zero does not pull. The value is saved as `internalConfig/snapScreenPixels` and is a property of this desk, not of `section: layout`. While dragging, a monitor edge within that distance of another monitor edge snaps to it. The axes are independent: opposite edges meet with no gap (left against right, top against bottom), and parallel edges line up (top against top, and the same for the other sides). The nearest edge wins. In separate mode the screen being dragged can also snap to the other screens of the same client. Overlap is kept: the computer you drop on top of another comes to the front. Hold Alt or Shift while dragging to ignore the magnet. The arrow keys nudge by 1 px, or by 10 px with Shift; hold Alt to nudge without snapping. Cyan dashed lines are the guides drawn while a snap is active. Orange 3 px lines are the edges that will switch the pointer.

A stack draws every member's name in a small list on the front screen, numbered from the front, with the front name slightly stronger. The list sits inside that screen. The front screen is brighter and casts a shadow; screens behind it are faded. Hovering a stack whose back screens are completely covered fans the members into separate cards so one can be clicked. The cards stay centered on that screen and do not follow the pointer, and the screen rectangle remains underneath them. Each card shows the computer name, its largest resolution, and its place as 1/N. The four stack buttons, and the same names on the right-click menu, reorder the selected computer. They stay disabled when it overlaps nothing.

## Example

`docs/examples/monitor-layout.conf` places sur3 to the left of the server's lower-left monitors and a Windows laptop to the right of the lower built-in panel. See that file for the coordinates.
