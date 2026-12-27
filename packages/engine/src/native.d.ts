/** @noSelfInFile */

// The functions the engine's C++ side puts in the global table cogs_native. Only @cogs/engine
// calls them; games go through its public API. engine/game reads the function names from this
// file, and a debug build checks them against the ones it registers, so keep one declaration per
// line in the form `function name(`. An optional module declares its own, eg ui/native.d.ts.
//
// Engine objects cross as integers that pack a slot, its generation and the kind of object, so
// passing the wrong kind is caught. A destroyed node, or the wrong kind of handle, raises an error
// naming the function in a debug build; a release build logs it once and does nothing.
declare namespace cogs_native {
    type NodeHandle = number & { readonly __cogsHandle: "node" };
    type TweenHandle = number & { readonly __cogsHandle: "tween" };
    type TextureHandle = number & { readonly __cogsHandle: "texture" };
    type FontHandle = number & { readonly __cogsHandle: "font" };
    type SoundHandle = number & { readonly __cogsHandle: "sound" };
    type AssetScopeHandle = number & { readonly __cogsHandle: "assetScope" };
    type VoiceHandle = number & { readonly __cogsHandle: "voice" };
    /** The null handle, eg a sprite with no texture. */
    type NullHandle = 0;

    type RootName = "world" | "screen";
    type HorizontalAnchor = "left" | "centre" | "right";
    type VerticalAnchor = "top" | "middle" | "bottom";
    type UiDirection = "up" | "down" | "left" | "right";
    type TweenProperty = "position" | "rotation" | "scale" | "opacity" | "tint";
    type Easing =
        | "linear"
        | "quadIn"
        | "quadOut"
        | "quadInOut"
        | "cubicIn"
        | "cubicOut"
        | "cubicInOut"
        | "backIn"
        | "backOut"
        | "backInOut"
        | "bounceIn"
        | "bounceOut"
        | "bounceInOut";
    type AssetState = "loading" | "ready" | "failed" | "unloaded";
    /** What only some platforms can do: a game closing itself, eg, is not for phones or web pages. */
    type PlatformFeature = "fullscreen" | "quit";
    /** The build a game runs in. */
    interface BuildInfo {
        engineVersion: string;
        gameVersion: string;
        /** Eg "debug" or "release". */
        configuration: string;
        /** Eg "Windows", "macOS" or "Emscripten". */
        platform: string;
        /** Of the running script bundle's text, as storage_checksum gives it. */
        scriptHash: string;
    }
    /** Writes a report; what was running, the message and the traceback are given together or not at all. */
    type ReportFunction = (reason: string, what?: string, message?: string, traceback?: string) => string | undefined;
    type PauseReason = "tactical" | "menu" | "background" | "debug";

    /** What the player used last; keyboard and mouse count as one. */
    type InputDevice = "keyboard" | "touch" | "controller";
    /** One source of an action, which works while the context is active; "" always is. */
    interface InputBinding {
        action: string;
        context: string;
        /**
         * An SDL scancode name (eg "Space", "A", "Left"), "mouse:left", "mouse:middle",
         * "mouse:right", "pad:south", "axis:left_x+", "touch" or "drag".
         */
        source: string;
    }

    /** What a pointer did to an interactive node, which has the pointer from press to release. */
    type UiPointerEventType =
        | "uiPress"
        | "uiRelease"
        /** After uiRelease, when that was over the node. */
        | "uiClick"
        /** The mouse only. While it is pressed, for the node it pressed alone. */
        | "uiEnter"
        | "uiLeave"
        /** The pointer passed the drag threshold, then moved on, then was let go (before uiRelease). */
        | "uiDragStart"
        | "uiDrag"
        | "uiDragEnd"
        /** A press landed outside the top scope's box; the node is the scope. */
        | "uiOutside";
    /**
     * uiNav, uiConfirm and uiCancel come from the engine's `ui` actions, addressed to the focused
     * node, else the top scope, else 0. uiNav repeats while held.
     */
    type UiEventType = UiPointerEventType | "uiFocus" | "uiBlur" | "uiNav" | "uiConfirm" | "uiCancel";

    /** One input or window event, in a table reused from frame to frame: only its type's fields are current. */
    interface FrameEvent {
        type:
            | "actionPressed"
            | "actionReleased"
            | "pointerDown"
            | "pointerMove"
            | "pointerUp"
            | "resize"
            | "backgrounded"
            | "foregrounded"
            /** The player picked up another device. */
            | "inputDevice"
            /** What input_capture was waiting for. */
            | "inputCaptured"
            /** Any controller. */
            | "gamepadConnected"
            /** The controller in use only, after the releases of what it held. */
            | "gamepadDisconnected"
            | UiEventType;
        /** The action, for actionPressed and actionReleased. */
        action: string;
        /** For inputDevice. */
        device: InputDevice;
        /** What was pressed, for inputCaptured, as an InputBinding's source. */
        binding: string;
        /** The node a ui event is for. The script may have destroyed it earlier in the frame. */
        node: NodeHandle | NullHandle;
        /** For uiNav. */
        direction: UiDirection;
        /** The pointer, for pointer events and UiPointerEventType: 0 for the mouse, touches from 1. */
        id: number;
        touch: boolean;
        /** A pointer in screen-root coordinates. */
        x: number;
        y: number;
        /** A pointer in world coordinates. */
        worldX: number;
        worldY: number;
        /** A resize's measurements, as view_metrics returns them. */
        width: number;
        height: number;
        pixelWidth: number;
        pixelHeight: number;
        displayScale: number;
        uiScale: number;
        safeLeft: number;
        safeTop: number;
        safeRight: number;
        safeBottom: number;
    }

    /** What the engine hands the frame function once a frame, in one reused table. */
    interface FrameBatch {
        /** Fixed ticks to run this frame; always 0 for a turn-based game. */
        ticks: number;
        /** How far real time is between the last tick and the next, in [0, 1). */
        alpha: number;
        /** Unscaled real seconds since the last frame. */
        delta: number;
        /** Tweens that finished this frame, in creation order: the first finishedCount entries. */
        finished: TweenHandle[];
        finishedCount: number;
        /** Input and window events in arrival order: the first eventCount entries. */
        events: FrameEvent[];
        eventCount: number;
    }

    /** Writes one line to the engine's log. */
    function log(message: string): void;

    /**
     * Calls fn(...args) protected. Returns nothing when it returns, else the error's message and
     * traceback, with bundle lines mapped to TypeScript files. Does not log.
     */
    function guard<Args extends unknown[]>(fn: (...args: Args) => void, ...args: Args): LuaMultiReturn<[message?: string, traceback?: string]>;
    /** Logs an error guard returned, counts it and keeps it as the latest; the engine recovers from it after the frame. */
    function report_error(what: string, message: string, traceback: string): void;

    // node: the view tree

    /** The root of the world tree, drawn under the camera, or of the screen tree over it. */
    function node_root(root: RootName): NodeHandle;
    /** A node appended as parent's last child. */
    function node_create(parent: NodeHandle): NodeHandle;
    /** Destroys the node, its subtree and their tweens. */
    function node_destroy(node: NodeHandle): void;
    function node_set_parent(node: NodeHandle, parent: NodeHandle): void;
    function node_set_position(node: NodeHandle, x: number, y: number): void;
    /** Radians, clockwise on screen. */
    function node_set_rotation(node: NodeHandle, radians: number): void;
    function node_set_scale(node: NodeHandle, x: number, y: number): void;
    /**
     * Gives the node a box its drawable fills, its position being the box's top left; called with
     * the node alone, takes the size away.
     */
    function node_set_size(node: NodeHandle, width?: number, height?: number): void;
    function node_set_visible(node: NodeHandle, visible: boolean): void;
    /** Whether pointers can press the node, which needs a size; they then stay away from the game. */
    function node_set_interactive(node: NodeHandle, interactive: boolean): void;
    function node_set_focusable(node: NodeHandle, focusable: boolean): void;
    /** Keeps pointers and focus off the node and its subtree. */
    function node_set_inert(node: NodeHandle, inert: boolean): void;
    /**
     * Makes the node a scope. The one drawn last confines pointers and focus to its subtree and,
     * when it has a size, takes every press outside its box.
     */
    function node_set_scope(node: NodeHandle, scope: boolean): void;
    function node_set_opacity(node: NodeHandle, opacity: number): void;
    /** Layers order drawing within a root; ties go to tree order. */
    function node_set_layer(node: NodeHandle, layer: number): void;
    /** A sprite's tint, a text's colour or a box's fill, straight alpha, each 0 to 1. */
    function node_set_tint(node: NodeHandle, r: number, g: number, b: number, a: number): void;
    /**
     * Draws a sprite at the node; texture 0 draws the tint alone. The pivot is the sprite's point at
     * the node, 0 to 1. On a node with a size the sprite fills its box instead.
     */
    function node_set_sprite(
        node: NodeHandle,
        texture: TextureHandle | NullHandle,
        width: number,
        height: number,
        pivotX: number,
        pivotY: number,
    ): void;
    /**
     * Draws text at the node, in the font at size (its em size), anchored by the given edges. Wrap
     * (default true) breaks lines too wide for a node with a layout; each is then aligned on its own.
     */
    function node_set_text(
        node: NodeHandle,
        font: FontHandle,
        size: number,
        text: string,
        horizontal: HorizontalAnchor,
        vertical: VerticalAnchor,
        wrap?: boolean,
    ): void;
    /** Fills the node's size with a rounded box in its tint, with a border of colour r, g, b, a inside the edge. */
    function node_set_box(node: NodeHandle, cornerRadius: number, borderWidth: number, r: number, g: number, b: number, a: number): void;
    function node_clear_drawable(node: NodeHandle): void;
    /** False once the node is destroyed; never an error. */
    function node_alive(node: NodeHandle): boolean;
    function node_position(node: NodeHandle): LuaMultiReturn<[number, number]>;
    /** The node's position in its root's coordinates. */
    function node_world_position(node: NodeHandle): LuaMultiReturn<[number, number]>;
    function node_rotation(node: NodeHandle): number;
    function node_scale(node: NodeHandle): LuaMultiReturn<[number, number]>;
    /** Width and height, or undefined for both when the node has no size. */
    function node_size(node: NodeHandle): LuaMultiReturn<[number | undefined, number | undefined]>;
    function node_opacity(node: NodeHandle): number;

    // view: the window the trees draw in

    /**
     * width, height, pixelWidth, pixelHeight, displayScale, uiScale, safeLeft, safeTop, safeRight and
     * safeBottom: the screen root's size and the safe insets are in dp.
     */
    function view_metrics(): LuaMultiReturn<[number, number, number, number, number, number, number, number, number, number]>;

    // ui

    /** The player's scale on top of the display's, held to 0.75 to 1.5. */
    function ui_set_scale(scale: number): void;
    /** Moves the focus to a node, or takes it away for 0. False when the node cannot have it. */
    function ui_focus(node: NodeHandle | NullHandle): boolean;
    function ui_focused(): NodeHandle | NullHandle;
    /** The scope that confines pointers and focus now, or 0 when there is none. */
    function ui_scope(): NodeHandle | NullHandle;
    /**
     * Focuses the nearest focusable node in a direction, or the first when none is focused. False
     * when there is none.
     */
    function ui_move_focus(direction: UiDirection): boolean;
    /** Whether to show the focus: the player last used keys or a controller, not a pointer. */
    function ui_focus_visible(): boolean;

    // tween: animations on real time

    /**
     * Animates a node's property towards a target: a and b are x and y for a position or scale, a
     * alone a rotation or opacity, and a to d the r, g, b and a of a tint. Replaces any tween on the
     * same property. Seconds for duration and delay.
     */
    function tween_to(
        node: NodeHandle,
        property: TweenProperty,
        a: number,
        b: number,
        c: number,
        d: number,
        duration: number,
        delay: number,
        easing: Easing,
    ): TweenHandle;
    /** A tween with no node, finishing after seconds. */
    function tween_timer(seconds: number): TweenHandle;
    /** Stops a tween without reporting it finished; one already finished is left alone. */
    function tween_cancel(tween: TweenHandle): void;
    function tween_active(tween: TweenHandle): boolean;

    // asset: loading by path into scopes

    function asset_scope(name: "global" | "scene"): AssetScopeHandle;
    function asset_create_scope(): AssetScopeHandle;
    /** Drops the scope's references; a created scope is then gone. */
    function asset_release_scope(scope: AssetScopeHandle): void;
    function asset_load_texture(path: string, scope: AssetScopeHandle): TextureHandle;
    function asset_load_font(path: string, scope: AssetScopeHandle): FontHandle;
    function asset_load_sound(path: string, scope: AssetScopeHandle): SoundHandle;
    function asset_state(asset: TextureHandle | FontHandle | SoundHandle): AssetState;
    /** A Ready texture's size in pixels, else 0, 0. */
    function asset_texture_size(texture: TextureHandle): LuaMultiReturn<[number, number]>;
    /** total, ready, failed and loading, counting each asset the scope holds once. */
    function asset_scope_progress(scope: AssetScopeHandle): LuaMultiReturn<[number, number, number, number]>;

    // audio

    /** Starts a sound; 0 when it cannot play, eg with no audio device or a sound not yet ready. */
    function audio_play(sound: SoundHandle, volume?: number): VoiceHandle | NullHandle;
    /** Stops a voice; one already finished is left alone. */
    function audio_stop(voice: VoiceHandle | NullHandle): void;
    function audio_playing(voice: VoiceHandle | NullHandle): boolean;
    /** Scales every sound, playing or to come; held to 0 (silent) to 1. */
    function audio_set_master_volume(volume: number): void;

    // clock: the game clock behind pause reasons and a time scale

    /** Holds a reason. "debug" is shared with the engine's hold on a script error, which a script cannot lift. */
    function clock_pause(reason: PauseReason): void;
    function clock_resume(reason: PauseReason): void;
    /** Whether any reason holds, or the given one. */
    function clock_paused(reason?: PauseReason): boolean;
    function clock_set_time_scale(scale: number): void;
    function clock_time_scale(): number;
    /** While paused, the next frame runs exactly one tick. */
    function clock_step(): void;
    /** Unscaled, unpaused real seconds of play. */
    function clock_play_time(): number;

    // input

    /**
     * Replaces all of the game's bindings; the engine's own stay. What is held lets go without an
     * event. The context "ui" and names starting "ui." are the engine's.
     */
    function input_set_bindings(bindings: readonly InputBinding[]): void;
    /** The contexts whose bindings work from now on: the game's, and "ui" for the engine's ui actions. */
    function input_set_contexts(contexts: readonly string[]): void;
    /** The next press on the device arrives as inputCaptured and drives no action. */
    function input_capture(device: "any" | "keyboard" | "controller"): void;
    function input_cancel_capture(): void;
    /** What to show a player for a binding: the key on their layout, or the controller's own name for a button. */
    function input_label(source: string): string;
    function input_device(): InputDevice;
    function input_held(action: string): boolean;

    // storage: the game's small text files, kept between runs. A name is lower-case letters, digits,
    // - and _, then ".json", in one folder at most, eg "reports/first.json"; any other is an error.

    /** The file's text, or undefined when there is none. */
    function storage_read(name: string): string | undefined;
    /** What the file held before its last write. */
    function storage_read_backup(name: string): string | undefined;
    /** Replaces the file in one step and keeps the old one as its backup. False, having logged, when it failed. */
    function storage_write(name: string, text: string): boolean;
    /** Sets a damaged file aside as name.corrupt; its backup stays. False when there is no file. */
    function storage_quarantine(name: string): boolean;
    /** Deletes the file and its backup. */
    function storage_remove(name: string): boolean;
    /** The names of the files in a folder, or beside the folders for "", in byte order; backups are left out. */
    function storage_list(folder: string): string[];
    /** The FNV-1a 64-bit hash of the text, as 16 hex digits. */
    function storage_checksum(text: string): string;

    // black_box: the engine's own copy of the running game, as plain-data text, from which it writes a
    // report when the script cannot. It must hold what GameHost.toReplay() returns, and the last snapshot.

    /** Forgets the game it held and starts on one with no actions and no snapshot. The seed is text. */
    function black_box_begin(seed: string, stateVersion: number, realTime: boolean): void;
    /** Adds an entry of the action log. */
    function black_box_action(entry: string, devOnly: boolean): void;
    /** The number of ticks run so far. */
    function black_box_ticks(ticks: number): void;
    /** Replaces the snapshot; ticks and logLength say where in the recording it is. */
    function black_box_snapshot(state: string, ticks: number, logLength: number): void;

    // app

    /** Only while startGame runs. The id names the player's folder. A tick rate of 0 is a turn-based game. The version is the game's, "0.0.0" by default. The state version is that of the rules' state. */
    function app_configure(id: string, title: string, designWidth: number, designHeight: number, tickRate: number, version?: string, stateVersion?: number): void;
    /**
     * Registers the function the engine calls once a frame, and the one that saves the game as
     * plain-data text for a hot reload to carry over. Flush writes files not yet saved: it is called
     * before the app closes, and as it goes to the background. Recover carries out a rung, 1 to 4, of
     * the ladder in engine/game's error_ladder.h, after a frame with errors. Report writes a report of
     * the game, about an error when given one, and returns its storage name, or nothing when it was
     * not written. Only while startGame runs.
     */
    function app_start(
        frame: (batch: FrameBatch) => void,
        save: () => string,
        flush?: () => void,
        recover?: (rung: number) => void,
        report?: ReportFunction,
    ): void;
    /** While startGame runs after a hot reload, or carries on from an earlier run, what the script saved then; else undefined. Ask after app_configure. */
    function app_carried_state(): string | undefined;
    /** Where the world camera looks: the world point at the design area's centre, and design pixels per world unit. */
    function app_set_camera(x: number, y: number, zoom: number): void;
    /** Quits with success after this frame. */
    function app_quit(): void;
    /** Fills the screen or goes back to a window, after this frame; nothing where it is not supported. */
    function app_set_fullscreen(fullscreen: boolean): void;
    function app_supports(feature: PlatformFeature): boolean;
    /** The storage name of the report of the crash the last run ended in, on the first call only; undefined when it did not crash. */
    function app_crash_report(): string | undefined;
    /** Eg "0.0.1". */
    function app_engine_version(): string;
    /** Which build is running; the game's version is known once startGame has run app_configure. */
    function app_build_info(): BuildInfo;
    /** Whole seconds since 1970, UTC, to stamp files with. */
    function app_wall_time(): number;
    /** Runs a full garbage collection at the end of this frame, in place of its budgeted step. */
    function app_collect_garbage(): void;

    // debug

    /** The scene ids from the bottom of the stack up, for the app's exit report. */
    function debug_scene_stack(names: readonly string[]): void;
    /** Live nodes, the two roots not counted. */
    function debug_node_count(): number;
    /** Script errors logged so far. */
    function debug_error_count(): number;
}
