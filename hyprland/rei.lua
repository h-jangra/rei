-- rei: Hyprland rules and possible keybinds for this shell.
-- Loaded from ~/.config/hypr/hyprland.lua (see the "rei" block there). Edit here, then `hyprctl reload`.

local E = "rei"   -- the shell binary (also acts as its own CLI)

------------------------------------------------------------------------------------------------------------------
-- Layer rules. Namespaces: rei-bar, rei-frame (the black screen frame), rei-wallpaper.
------------------------------------------------------------------------------------------------------------------

-- Blur behind the bar. ignore_alpha must stay above 0: the float and island styles leave parts of the bar surface
-- transparent, and those must not be blurred. 0.35 also skips the faint anti-aliased fringe of the curved edges (hug
-- pieces, rounded ends): blurred, that fringe showed as light dots over white windows. The price: a bar more see-through
-- than barOpacity 35 is not blurred at all.
-- xray = false lets the blur show the windows under the bar, not just the wallpaper.
hl.layer_rule({match = {namespace = "rei-bar"}, blur = true, xray = false, ignore_alpha = 0.35})

-- Wallpaper selector (an overlay layer, not a window). Same blur as the bar so it follows `barOpacity`;
-- It grows in from its centre by itself (the shell animates it, no_anim below), the same on every compositor. ignore_alpha 0.35 for the same reason as the bar: with 0 the
-- whole rectangle of the surface was blurred, corners outside the rounded panel included, and the faint fringe of the curve
-- showed as light dots over bright wallpapers. (Like the bar: a barOpacity under 35 turns its blur off.)
hl.layer_rule({match = {namespace = "rei-selector"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-selector"}, no_anim = true})

-- Screenshot tool (a full screen overlay holding the frozen screen): it must appear and vanish at once, or the picture would seem to jump.
hl.layer_rule({match = {namespace = "rei-capture"}, no_anim = true})

-- Launcher (overlay). Its surface is bigger than the pill (room for the drop shadow), so ignore_alpha has to sit
-- between the shadow (at most ~0.22 near the pill) and the pill itself (barOpacity, 0.5 by default): only the
-- painted pill gets blurred, not the shadow or the empty margin. If you set barOpacity below 25 the blur turns off.
hl.layer_rule({match = {namespace = "rei-launcher"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-launcher"}, no_anim = true})

-- Notification popups (cards at the top right). Same blur as the bar so they follow barOpacity; the surface is much
-- taller than the cards, so ignore_alpha keeps the blur off the transparent rest.
hl.layer_rule({match = {namespace = "rei-notifications"}, blur = true, xray = false, ignore_alpha = 0.05})
hl.layer_rule({match = {namespace = "rei-notifications"}, no_anim = true})

-- Notification panel (history card that opens from the bell). Its surface is bigger than the card (room for the drop
-- shadow), so ignore_alpha sits above the faint shadow: only the card is blurred.
hl.layer_rule({match = {namespace = "rei-notif-panel"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-notif-panel"}, no_anim = true})

-- Player card (opens from the media widget). It animates itself like the clock popup. The card is opaque (its own blurred cover), so no compositor blur.
hl.layer_rule({match = {namespace = "rei-media"}, no_anim = true})

-- Clock popup: it animates itself (grows out of the clock, shrinks back into it), so Hyprland must not add its own popin/fade on top.
hl.layer_rule({match = {namespace = "rei-clock"}, no_anim = true})
-- Blur behind the card, so it follows barOpacity like the other panels (ignore_alpha keeps it off the faint shadow).
hl.layer_rule({match = {namespace = "rei-clock"}, blur = true, xray = false, ignore_alpha = 0.35})

-- Dock (the bottom pill): it slides itself when it auto-hides, so no Hyprland animation; the same blur as the bar's cards.
-- Overview strip (SUPER + O): the dark band and the thumbnails are translucent, so what is behind (wallpaper, widgets) is blurred like the
-- bar. No animation: the strip is drawn at once and the windows slide by themselves with the gap.
hl.layer_rule({match = {namespace = "rei-overview"}, blur = true, xray = false, ignore_alpha = 0.2})
hl.layer_rule({match = {namespace = "rei-overview"}, no_anim = true})

hl.layer_rule({match = {namespace = "rei-dock"}, no_anim = true})
hl.layer_rule({match = {namespace = "rei-dock"}, blur = true, xray = false, ignore_alpha = 0.35})

-- On-screen display (volume / brightness bar at the right edge). Opaque, so no blur; it just slides in from the edge.
hl.layer_rule({match = {namespace = "rei-osd"}, no_anim = true})

-- Desktop visualizer: a background layer under the widgets, drawn each frame, so no fade or slide when it appears.
hl.layer_rule({match = {namespace = "rei-desk-viz"}, no_anim = true})

-- The frame is solid black: nothing to blur. The wallpaper is a plain background layer.
-- hl.layer_rule({match = {namespace = "rei-frame"}, blur = false})

------------------------------------------------------------------------------------------------------------------
-- Keybinds: all of them (the shell's, the apps', windows, workspaces, media...) are one table that Tools > Keybinds edits.
-- See hyprland/binds.lua. Your own Lua binds can still go in hypr/custom/keybinds.lua.
------------------------------------------------------------------------------------------------------------------
do
    local ok, err = pcall(dofile, os.getenv("HOME") .. "/.config/rei/hyprland/binds.lua")
    if not ok then print("rei keybinds: " .. tostring(err)) end
end

-- Settings app (rei-settings): a normal window, always floating, centred and with a fixed size.
hl.window_rule({
    name  = "rei-settings",
    match = { class = "^rei-settings$" },

    float  = true,
    center = true,
    size   = "1000 720",
    -- The app draws its own rounded corners (radius 36). The compositor rounds the window to the same radius, so a blur turned on in Rules
    -- (or a see-through window) is cut to that shape and does not show in the corners. It adds no border or shadow of its own.
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,   -- blur is off by default (a rule in Settings > Hyprland > Rules can turn it on)
    no_dim      = true,
    decorate    = false,
})

-- Tools app (rei-tools): a normal window, always floating, centred and with a fixed size.
hl.window_rule({
    name  = "rei-tools",
    match = { class = "^rei-tools$" },

    float  = true,
    center = true,
    size   = "1240 740",
    -- The app draws its own rounded corners (radius 36). The compositor rounds the window to the same radius, so a blur turned on in Rules
    -- (or a see-through window) is cut to that shape and does not show in the corners. It adds no border or shadow of its own.
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,   -- blur is off by default (a rule in Settings > Hyprland > Rules can turn it on)
    no_dim      = true,
    decorate    = false,
})

-- Files picker opens in front of Tools without changing normal Files windows.
hl.window_rule({
    name  = "rei-files-picker",
    match = { class = "^rei-files-picker$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.6) (monitor_h*0.7)",
})

-- Calculator is always a floating window in the middle of the screen.
hl.window_rule({
    name  = "rei-calculator",
    match = { class = "^rei-calculator$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.5) (monitor_h*0.78)",
})

-- Disk Manager is always a floating window in the middle of the screen.
hl.window_rule({
    name  = "rei-disks",
    match = { class = "^rei-disks$" },
    float  = true,
    center = true,
    size   = "(monitor_w*0.59) (monitor_h*0.58)",
})

-- Task Manager (rei-tools tasks): the same kind of window as Tools, with a name of its own.
hl.window_rule({
    name  = "rei-tasks",
    match = { class = "^rei-tasks$" },

    float  = true,
    center = true,
    size   = "1240 740",
    rounding    = 36,
    border_size = 0,
    no_shadow   = true,
    no_blur     = true,
    no_dim      = true,
    decorate    = false,
})

-- scrcpy (the phone mirror that Tools > Phone starts): the window is always floating and centred, so it keeps the shape of the phone's screen
-- instead of being tiled.
hl.window_rule({
    name  = "rei-scrcpy",
    match = { class = "^scrcpy$" },

    float  = true,
    center = true,
})

-- Window rules made in Settings > Hyprland > Rules: a table (~/.config/hypr/windowrules.tsv). See hyprland/rules.lua.
do
    local ok, err = pcall(dofile, os.getenv("HOME") .. "/.config/rei/hyprland/rules.lua")
    if not ok then print("rei rules: " .. tostring(err)) end
end
-- (Loaded after the rules of the shell's own windows above: the last rule that matches wins, so a rule made here can change what they set, like the blur.)

-- Start the shell with the session, under its watchdog (scripts/watchdog.sh restarts it after a crash).
hl.on("hyprland.start", function()
    hl.exec_cmd(os.getenv("HOME") .. "/.config/rei/scripts/watchdog.sh")
end)

-- Power menu (overlay with lock, logout, suspend, shutdown, hibernate, reboot).
hl.layer_rule({match = {namespace = "rei-power"}, blur = true, xray = false, ignore_alpha = 0})
hl.layer_rule({match = {namespace = "rei-power"}, no_anim = true})

-- Window switcher (Alt+Tab): the bind opens it and moves to the next window; letting go of Alt picks it. Shift goes backwards.
hl.layer_rule({match = {namespace = "rei-switcher"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-switcher"}, no_anim = true})

-- Password dialog (polkit): a scrim over the screen with the dialog in the middle (solid), so only the scrim is blurred.
hl.layer_rule({match = {namespace = "rei-polkit"}, blur = true, xray = false, ignore_alpha = 0})
hl.layer_rule({match = {namespace = "rei-polkit"}, no_anim = true})

-- Control center (opens from the avatar). Its surface is bigger than the card (room for the shadow), so ignore_alpha
-- sits above the faint shadow: only the card is blurred.
hl.layer_rule({match = {namespace = "rei-control"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-control"}, no_anim = true})

-- Menu of a tray icon (drawn by the shell from the app's own menu). Same as the control center: blur only under the card, not
-- under its faint shadow.
hl.layer_rule({match = {namespace = "rei-tray-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-tray-menu"}, animation = "popin 85%"})

-- Volume popup (a left click on the volume icon: the output and input devices). The same card as the tray menu: blur under
-- the card only, and the same pop-in.
hl.layer_rule({match = {namespace = "rei-audio-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
-- It animates itself (it grows out of the volume icon and is swallowed back into it), so no Hyprland pop-in on top.
hl.layer_rule({match = {namespace = "rei-audio-menu"}, no_anim = true})

-- Bluetooth popup (the bar's Bluetooth icon): the same card, blur under it only, and it animates itself like the volume popup.
hl.layer_rule({match = {namespace = "rei-bt-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-bt-menu"}, no_anim = true})

-- Removable drives popup (the bar's drives icon): the same card, blur under it only, and it animates itself.
hl.layer_rule({match = {namespace = "rei-drives-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-drives-menu"}, no_anim = true})

-- Game overlay and crosshair: they animate themselves; no blur (the game stays sharp under the dimming)
hl.layer_rule({match = {namespace = "rei-game-overlay"}, no_anim = true})
hl.layer_rule({match = {namespace = "rei-crosshair"}, no_anim = true})

-- The dynamic island's expansion: the island's own body grows into a card (an overlay that takes the island's place), so it blurs like the bar
-- and animates itself.
hl.layer_rule({match = {namespace = "rei-island-card"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-island-card"}, no_anim = true})

-- Desktop menu (right click on the wallpaper): blur under its cards only, and the same pop-in as the control center.
hl.layer_rule({match = {namespace = "rei-desktop-menu"}, blur = true, xray = false, ignore_alpha = 0.35})
hl.layer_rule({match = {namespace = "rei-desktop-menu"}, no_anim = true})

-- To-Do desktop widget: blur under its card. The card is 90% opaque; its soft shadow (50% at most, a little more just under the card
-- because it is drawn 3 px lower) must not be blurred, or a dark band shows below the card: ignore_alpha sits between the two.
hl.layer_rule({match = {namespace = "rei-widget-todo"}, blur = true, xray = false, ignore_alpha = 0.6})

-- Calendar desktop widget: a card of 94% opacity, blurred under it like the To-Do.
hl.layer_rule({match = {namespace = "rei-widget-calendar"}, blur = true, xray = false, ignore_alpha = 0.6})

-- Resources desktop widget: four translucent tiles (the empty part of each is 34% opaque, so ignore_alpha has to sit under 0.34), blurred
-- under the tiles. The widget's own shadow reaches at most ~0.25 outside the tiles, so 0.3 keeps the blur off it.
hl.layer_rule({match = {namespace = "rei-widget-resources"}, blur = true, xray = false, ignore_alpha = 0.3})

-- Desktop widgets (every layer called rei-widget-<name>, so a new widget needs no new rule): no open / close / resize
-- animation. A drag makes the surface the whole screen and back to a card; Hyprland would animate that as a big zoom (the
-- "boing"). The widgets draw their own movement.
hl.layer_rule({match = {namespace = "rei-widget-.*"}, no_anim = true})

-- Settings that only make sense on one machine go in hyprland/local.lua (not in git): this file is the same for everybody.
do
    local path = os.getenv("HOME") .. "/.config/rei/hyprland/local.lua"
    local f = io.open(path, "r")
    if f then
        f:close()
        local ok, err = pcall(dofile, path)
        if not ok then print("rei: " .. tostring(err)) end
    end
end

-- Options saved from the Hyprland page of the settings (the same files end4-pC writes). hyprland.lua of end4-pC already
-- requires them; if yours does not, they are loaded here.
do
    local home = os.getenv("HOME")
    local f = io.open(home .. "/.config/hypr/hyprland.lua", "r")
    local main = f and f:read("*a") or ""
    if f then f:close() end
    if not main:find("shellOverrides", 1, true) then
        for _, name in ipairs({"main", "animations"}) do
            local path = home .. "/.config/hypr/hyprland/shellOverrides/" .. name .. ".lua"
            local o = io.open(path, "r")
            if o then
                o:close()
                local ok, err = pcall(dofile, path)
                if not ok then print("rei: " .. tostring(err)) end
            end
        end
    end
end

-- Unlock is animated by the locker after the session lock is released.
hl.layer_rule({match = {namespace = "rei-unlock"}, no_anim = true})
