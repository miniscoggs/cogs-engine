// The demo page's test hooks, in builds with the debug host only: ?sim=demo.sim fetches an input
// script into the program's file system as /input.sim, for --simulate /input.sim, and ?report=1
// posts the program's output to /progress as it runs and to /result when its summary line prints.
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

    if (query.get("sim")) {
        Module["preRun"] = [].concat(Module["preRun"] || [], function () {
            addRunDependency("sim");
            fetch(query.get("sim")).then(function (response) { return response.text(); })
                .then(function (text) { FS.writeFile("/input.sim", text); })
                .finally(function () { removeRunDependency("sim"); });
        });
    }
})();
