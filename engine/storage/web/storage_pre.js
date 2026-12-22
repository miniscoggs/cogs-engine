// Keeps a game's files in the browser's IndexedDB. Runs before the program: it holds main() back
// until the files are loaded, then links /cogs_storage to them. If they do not load, /cogs_storage
// becomes a plain folder and nothing is stored, since storing would delete what did not load.
(function () {
    var mountPoint = "/cogs/@COGS_STORAGE_NAME@"; // also the database's name
    var loadTimeoutMs = 5000;
    var loaded = false;
    var storing = false;
    var changedSince = false;

    function store() {
        if (!loaded) {
            return;
        }
        if (storing) {
            changedSince = true;
            return;
        }
        storing = true;
        FS.syncfs(false, function (error) {
            storing = false;
            if (error) {
                err("storage: the browser did not store the files: " + error);
            }
            if (changedSince) {
                changedSince = false;
                store();
            }
        });
    }

    function load() {
        var settled = false;
        function finish(error) {
            if (settled) {
                return;
            }
            settled = true;
            clearTimeout(timer);
            if (error) {
                err("storage: the saved files did not load, so nothing is kept this time: " + error);
            } else {
                FS.symlink(mountPoint, "/cogs_storage");
                loaded = true;
            }
            removeRunDependency("cogs-storage");
        }
        addRunDependency("cogs-storage");
        var timer = setTimeout(function () { finish("timed out"); }, loadTimeoutMs);
        try {
            FS.mkdirTree(mountPoint);
            FS.mount(IDBFS, {}, mountPoint);
            FS.syncfs(true, finish);
        } catch (error) {
            finish(error);
        }
    }

    var pending = 0;
    Module["cogsStorage"] = {
        // after the current frame, so its writes are stored together
        persist: function () {
            clearTimeout(pending);
            pending = setTimeout(store, 0);
        }
    };
    Module["preRun"] = [].concat(Module["preRun"] || [], load);
    if (typeof document !== "undefined") {
        document.addEventListener("visibilitychange", function () {
            if (document.visibilityState === "hidden") {
                store();
            }
        });
        window.addEventListener("pagehide", store);
    }
})();
