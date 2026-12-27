// A game page's test hooks, in every web app that links cogs_dev: ?sim=demo.sim fetches an input
// script into the program's file system as /input.sim, for --simulate /input.sim, ?replay=URL a saved
// report as /replay.json, for --replay /replay.json, and ?report=1 posts the program's output to
// /progress as it runs and to /result when its summary line prints.
(function () {
    var query = new URLSearchParams(location.search);
    var pageLog = "";

    function post(path) {
        fetch(path, { method: "POST", body: pageLog });
    }

    if (query.get("report")) {
        setInterval(function () { post("/progress"); }, 3000);
        Module["print"] = function (text) {
            console.log(text);
            pageLog += text + "\n";
            if (text.startsWith("{\"app\"")) { // the run summary, the program's last line
                post("/result");
            }
        };
        Module["printErr"] = function (text) {
            console.error(text);
            pageLog += text + "\n";
        };
    }

    function fetchFile(name, url, path) {
        if (!url) {
            return;
        }
        Module["preRun"] = [].concat(Module["preRun"] || [], function () {
            addRunDependency(name);
            fetch(url).then(function (response) { return response.text(); })
                .then(function (text) { FS.writeFile(path, text); })
                .finally(function () { removeRunDependency(name); });
        });
    }

    fetchFile("sim", query.get("sim"), "/input.sim");
    fetchFile("replay", query.get("replay"), "/replay.json");
})();
